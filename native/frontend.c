/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 abdulahmad and contributors
 *
 * The Genesis port's window, replacing PulseMan's SDL2 front end (mdrt_sdl_run) with Overbar's
 * platform layer (docs/PLATFORM.md). The same entry point (mdrt/platform_sdl2.h): the game runs on its
 * own thread against the mdrt platform handshake, this thread runs the window.
 *
 * The ROM is looked for beside the program (any name, a common Genesis extension: .gen .md .bin
 * .smd) and each candidate is asked whether it is the right cartridge. Not in this front end (PulseMan's
 * window had them): the ROM browser, screenshots and GIF recording, rewind, state slots, the pixel
 * filters (Scale2x, MMPX, xBR). Online play: the overlay's Online page (net.c's window sessions);
 * once a session's match begins the console powers on again for it, from a new cartridge (no save RAM
 * read or written while it lasts).
 */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif
#include "mdrt/platform_sdl2.h"
#include "mdrt/settings.h"
#include "mdrt/vdp.h"
#include "overbar/plat.h"
#include "overbar/box.h"
#include "overbar/plat_pads.h"
#include "overbar/net.h"
#include "native.h"
#include "leaguefmt.h"
#include "replaymouse.h"
#include "rules.h"
#include "overbar/postfx.h"
#include "overbar/screen.h"
#include "segacd.h"
#include "sfxall.h"
#include "mixbus.h"
#include "debugcodes.h"
#include "fightrate.h"
#include "mods_tree.h"
#include "whiteice.h"
#include "layers.h"
#include "benchfloor.h"
#include "skintone.h"
#include "rinklines.h"
#include "btnicons.h"
#include "rom.h"
#include "cardcolor.h"
#include "deluxetitle.h"
#include "wide.h"
#include "square.h"
#include "compose.h"
#include "ext.h"
#include "overbar/sides.h"
#include "mdrt/menu.h"
#include "controls.h"
#include "score92color.h"
#ifdef _WIN32
#include <SDL_syswm.h>
#endif

#define SETTINGS "settings.ini"


#define SQUEUE 3                                      /* frames of sound queued before the game is let go on */

/* the Genesis pad's buttons, then the extra buttons (mods/extrabuttons/padx.c, the Game page's Extra buttons): nothing mapped to them at first; the
 * Controls window (controls_win.c) or settings.ini (pad1.goalie=G, controller.line_a=lefttrigger ...) maps them */
enum { BUTTONS = 17 };
#define PADX_BIT(x) (1u << (15 + (x)))                    /* (an extra's bit from ob_pads_read: PADX_GOALIE (1) .. PADX_LINE_C) */
static const ob_pad_button buttons[BUTTONS] = {
    { "up", MDRT_PAD_UP, "Up", "I", "", NULL, 0 },       { "down", MDRT_PAD_DOWN, "Down", "K", "", NULL, 0 },
    { "left", MDRT_PAD_LEFT, "Left", "J", "", NULL, 0 }, { "right", MDRT_PAD_RIGHT, "Right", "L", "", NULL, 0 },
    { "a", MDRT_PAD_A, "Z", "Q", "x", "A", 0 },          { "b", MDRT_PAD_B, "X", "W", "a", "B", 0 },
    { "c", MDRT_PAD_C, "C", "E", "b", "C", 0 },          { "start", MDRT_PAD_START, "Return", "Tab", "start", "pause", 0 },
    { "x", MDRT_PAD_X, "", "", "leftshoulder", "X", 0 }, { "y", MDRT_PAD_Y, "", "", "y", "Y", 0 },
    { "z", MDRT_PAD_Z, "", "", "rightshoulder", "Z", 0 }, { "mode", MDRT_PAD_MODE, "", "", "", "Mode", 0 },
    { "goalie", PADX_BIT(PADX_GOALIE), "", "", "", "Take the goalie", 1 },
    { "goalie_mode", PADX_BIT(PADX_GOALIE_MODE), "", "", "", "Manual / auto goalie", 1 },
    { "line_a", PADX_BIT(PADX_LINE_A), "", "", "", "Line A", 1 },
    { "line_b", PADX_BIT(PADX_LINE_B), "", "", "", "Line B", 1 },
    { "line_c", PADX_BIT(PADX_LINE_C), "", "", "", "Line C", 1 },
};

/* a player's buttons as the console's pad word: the Genesis pad's 12 bits; an extra button held (the first, by number) is bit 12 with
 * its number in bits 8-11, in place of X, Y, Z and Mode, which the game's 3 button pad never reads (src/hal.h pad_extra). Online the
 * word is what goes to the other machines, so every one plays the same extra */
static uint16_t pad_word(uint32_t b)
{
    uint16_t w = (uint16_t)(b & 0xFFF);
    for (int x = 1; x < PADX_COUNT; x++)
        if (b & PADX_BIT(x)) return (uint16_t)((w & ~0x0F00u) | 0x1000u | (unsigned)x << 8);
    return w;
}

/* an extension's menus with today's buttons (ext_menu_faces): a PlayStation's or an Xbox's face buttons (by position B south, C
 * east, A west) press what the menu asks of them, while Button icons shows that pad's */
static uint16_t menu_faces(int player, uint16_t w)
{
    uint16_t face[3];
    int set = btnicons_for(btnicons_pad_kind(ob_pads_controller(player)));
    if ((set != BTNICONS_PS && set != BTNICONS_XBOX) || !ext_menu_faces(face)) return w;
    uint16_t o = (uint16_t)(w & ~(MDRT_PAD_A | MDRT_PAD_B | MDRT_PAD_C));
    if (w & MDRT_PAD_B) o |= face[0];
    if (w & MDRT_PAD_C) o |= face[1];
    if (w & MDRT_PAD_A) o |= face[2];
    return o;
}

static struct {
    const mdrt_sdl_options *o;
    mdrt_config *cfg;
    mdrt_game_fn game;
    void *user;
    mdrt *m;
    SDL_Thread *thread;
    SDL_atomic_t done, stop, quit, fresh;
    SDL_mutex *lock;
    uint32_t picture[WIDE_MAX_W * 240], shown[WIDE_MAX_W * 240];   /* (rows WIDE_MAX_W apart) */
    int width, height, wide, square;                  /* wide: the picture is a widescreen one (wide.h); square: a square pixels one (square.h) */
    SDL_atomic_t buttons[MDRT_PADS];
    SDL_AudioDeviceID dev;
    unsigned rate, queued, waits;
    uint64_t next_tick;
    mdrt_settings *set;
    char set_path[1100], sram_file[1100];
    uint8_t *rom;
    int *opt_values;
    int adaptor;
    int session;                                      /* the console is a session's */
} F;

/* ---- settings: settings.ini beside the program ---- */

static const char *beside(const char *name)
{
    static char path[1100];
    char *base = SDL_GetBasePath();
    snprintf(path, sizeof path, "%s%s", base ? base : "", name);
    SDL_free(base);
    return path;
}

static void settings_write(void)
{
    size_t n;
    char *text;
    FILE *f;
    if (!F.set || !mdrt_settings_dirty(F.set)) return;
    n = mdrt_settings_format(F.set, NULL, 0);
    text = malloc(n);
    f = text ? fopen(F.set_path, "wb") : NULL;
    if (f) {
        mdrt_settings_format(F.set, text, n);
        if (fwrite(text, 1, n - 1, f) == n - 1) mdrt_settings_clean(F.set);
        fclose(f);
    }
    free(text);
}

static void settings_load(void)
{
    FILE *f;
    F.set = mdrt_settings_new();
    snprintf(F.set_path, sizeof F.set_path, "%s", F.o->settings_path ? F.o->settings_path : beside(SETTINGS));
    f = fopen(F.set_path, "rb");
    if (f) {
        long n;
        char *text;
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fseek(f, 0, SEEK_SET);
        text = n > 0 ? malloc((size_t)n) : NULL;
        if (text && fread(text, 1, (size_t)n, f) == (size_t)n) mdrt_settings_parse(F.set, text, (size_t)n);
        free(text);
        fclose(f);
    } else {
        static const char head[] =
            "# NHL '94's settings: edit them while the game is closed. Keys are SDL's key names, empty for\n"
            "# none (A, 1, F1, Up, Return, Space, Tab, Left Shift, Keypad 8 ...). Controller buttons are SDL's\n"
            "# names: a b x y back start leftshoulder rightshoulder leftstick rightstick guide, and\n"
            "# lefttrigger righttrigger. playerN.controller: the controller slot player N plays with (0: none;\n"
            "# controllers take slots 1-8 as they are plugged in). Esc or ` opens and closes the Overbar overlay (Backspace is Back)\n"
            "# (Controllers sets a controller up). F12 shows the stats. The EA 4 Way Play adaptor is in when\n"
            "# player 3 or 4 has keys or a controller at power on. goalie, goalie_mode, line_a, line_b and line_c are the\n"
            "# extra buttons (the Game page's Extra buttons). mouse.left / right / middle: the button each mouse button presses.\n";
        mdrt_settings_parse(F.set, head, sizeof head - 1);
    }
}

/* settings.ini lines nothing reads any more dropped (the old window's video, audio, key and netplay lines, and the
 * rules taken out on 2026-11-25): kept are the options' (the rules, the roster set, game.speed), the pads', controllers'
 * and mouse's bindings and sides.at_start */
static int settings_read(const char *key)
{
    static const char *const prefixes[] = { "pad", "player", "controller.", "mouse.", "sides.at_start" };
    for (size_t k = 0; k < sizeof prefixes / sizeof *prefixes; k++) if (!strncmp(key, prefixes[k], strlen(prefixes[k]))) return 1;
    for (int i = 0; i < F.o->noptions; i++) if (F.o->options[i].key && !strcmp(key, F.o->options[i].key)) return 1;
    return 0;
}

static void settings_prune(void)
{
    size_t n = mdrt_settings_format(F.set, NULL, 0);
    char *text = malloc(n), *line, *next;
    if (!text) return;
    mdrt_settings_format(F.set, text, n);
    for (line = text; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *eq = strchr(line, '=');
        if (line[0] == '#' || line[0] == ';' || !eq) continue;
        while (eq > line && eq[-1] == ' ') eq--;
        *eq = 0;
        if (line[0] && !settings_read(line)) mdrt_settings_remove(F.set, line);
    }
    free(text);
}

static const char *pads_get(const char *key, const char *def)
{
    mdrt_settings_default(F.set, key, def ? def : "");
    return mdrt_settings_get(F.set, key);
}
static void pads_set(const char *key, const char *value) { mdrt_settings_set(F.set, key, value); }

/* ---- the game's options (the rules pages' values), from the settings ---- */

static int named(const char *v, const char *const *names, int n, int fallback)
{
    for (int i = 0; v && i < n; i++) if (!strcmp(v, names[i])) return i;
    return fallback;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void options_from_settings(void)
{
    const mdrt_sdl_options *o = F.o;
    if (o->noptions <= 0) return;
    F.opt_values = calloc((size_t)o->noptions, sizeof *F.opt_values);
    if (!F.opt_values) return;
    for (int i = 0; i < o->noptions; i++) {
        const mdrt_sdl_option *op = &o->options[i];
        if (!op->key) continue;                           /* (a rule number no one uses: native/ext.h) */
        if (op->count > 0) {
            int def = clampi(op->def, 0, op->count - 1);
            const char *v;
            mdrt_settings_default(F.set, op->key, op->names[def]);
            v = mdrt_settings_get(F.set, op->key);
            F.opt_values[i] = named(v, op->names, op->count, def);
            if (op->browse && o->options_pick && v && *v && named(v, op->names, op->count, -1) < 0) {   /* a path found before */
                char why[200] = "";
                int k = o->options_pick(i, v, why, sizeof why, F.user);
                if (k >= 0 && k < op->count) F.opt_values[i] = k;
                else fprintf(stderr, "%s: %s (%s instead)\n", v, why[0] ? why : "not one it takes", op->names[def]);
            }
            if (op->numbers) {
                char *end;
                long n = v ? strtol(v, &end, 10) : 0;
                if (named(v, op->names, op->count, -1) < 0 && v && end != v && !*end && n >= op->min && n <= op->max) F.opt_values[i] = (int)n;
                else F.opt_values[i] = op->numbers[F.opt_values[i]];
            }
        } else {
            char v[24];
            snprintf(v, sizeof v, "%d", op->def);
            mdrt_settings_default(F.set, op->key, v);
            F.opt_values[i] = mdrt_settings_get_int(F.set, op->key, op->def);
        }
    }
    if (o->options_changed) o->options_changed(-1, F.opt_values, F.user);   
}

/* ---- the ROM beside the program ---- */

static int ext_ok(const char *name)
{
    static const char *const ext[] = { ".gen", ".md", ".bin", ".smd" };
    size_t n = strlen(name);
    for (size_t i = 0; i < sizeof ext / sizeof *ext; i++) {
        size_t e = strlen(ext[i]);
        if (n > e && !SDL_strcasecmp(name + n - e, ext[i])) return 1;
    }
    return 0;
}

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    long n;
    uint8_t *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = n > 0 && n <= (8 << 20) ? malloc((size_t)n) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *size = b ? (size_t)n : 0;
    return b;
}

/* the file if it is the cartridge (the game's rom_check says so); else NULL and why */
static uint8_t *try_rom(const char *path, size_t *size, char *why, size_t why_size)
{
    size_t n;
    uint8_t *b = read_file(path, &n);
    const char *bad;
    if (!b) { snprintf(why, why_size, "%s: cannot read", path); return NULL; }
    if (n % 0x4000 == 512) { memmove(b, b + 512, n - 512); n -= 512; }   /* (a copier's header) */
    bad = F.o->rom_check ? F.o->rom_check(b, n, F.user) : NULL;
    if (bad) { snprintf(why, why_size, "%s: %s", path, bad); free(b); return NULL; }
    *size = n;
    return b;
}

static int scan_dir(const char *dir, char *why, size_t why_size)
{
    DIR *d = opendir(dir && *dir ? dir : ".");
    struct dirent *e;
    int seen = 0;
    if (!d) return 0;
    while ((e = readdir(d))) {
        char path[1300];
        size_t n;
        uint8_t *b;
        if (!ext_ok(e->d_name)) continue;
        seen++;
        snprintf(path, sizeof path, "%s%s", dir ? dir : "", e->d_name);
        if ((b = try_rom(path, &n, why, why_size))) {
            F.rom = b;
            if (F.o->rom_use) F.o->rom_use(b, n, F.user);
            closedir(d);
            return 1;
        }
    }
    closedir(d);
    if (!seen) snprintf(why, why_size, "no %s file is beside the program", ".gen, .md, .bin or .smd");
    return 0;
}

static int find_rom(char *why, size_t why_size)
{
    char *base = SDL_GetBasePath();
    int ok = 0;
    why[0] = 0;
    if (F.o->rom_path && *F.o->rom_path) {              /* --rom: that file */
        size_t n;
        uint8_t *b = try_rom(F.o->rom_path, &n, why, why_size);
        if (b) { F.rom = b; if (F.o->rom_use) F.o->rom_use(b, n, F.user); return 1; }
        return 0;
    }
    ok = scan_dir(base, why, why_size);
    if (!ok) {                                             /* (the working directory too: a run from the source folder) */
        char w2[400] = "";
        ok = scan_dir(NULL, w2, sizeof w2);
        if (!ok && !strstr(w2, "no ")) snprintf(why, why_size, "%s", w2);
    }
    SDL_free(base);
    return ok;
}

/* ---- the game's thread and the platform handshake ---- */

static int ending(void) { return SDL_AtomicGet(&F.quit) || SDL_AtomicGet(&F.stop); }

static int hold_other;                                /* the same, less a full-window screen (the intro movie is one) */
static int hold_state;                                /* the overlay, the setup screen or a full-window screen (the box) is open */
static int bar_hold;                                  /* (Windows) the window's menu bar or sizing loop is running, offline */

static void sram_save(void)
{
    mdrt_sram *r = F.m ? mdrt_get_sram(F.m) : NULL;
    FILE *f;
    if (!r || !F.sram_file[0] || !r->size || !r->dirty) return;
    f = fopen(F.sram_file, "wb");
    if (!f) {                                          /* (said once: it is tried again every 300 frames) */
        static int said;
        if (!said++) fprintf(stderr, "save RAM: %s cannot be written\n", F.sram_file);
        return;
    }
    if (fwrite(r->bytes, 1, r->size, f) == r->size) r->dirty = 0;
    fclose(f);
}

static void sram_load(void)
{
    mdrt_sram *r = mdrt_get_sram(F.m);
    FILE *f;
    if (!F.sram_file[0] || !r->size) return;
    f = fopen(F.sram_file, "rb");
    if (!f) return;
    if (fread(r->bytes, 1, r->size, f) != r->size) fprintf(stderr, "%s: short save RAM file\n", F.sram_file);
    fclose(f);
}

static ob_host host;                                  /* (Overbar's settings: defined below) */
static SDL_atomic_t after_movie;                      /* (intro_tick) a movie was just on the window: the picture before it is not faded out again after it */
static SDL_atomic_t screen_changed;                   /* (present) the picture's width changed: ob_pads_mouse_fresh in the window's loop */
static void present(void *user, const uint16_t *px, int w, int h, int pitch)
{
    (void)user;
    static uint32_t pic[320 * 240];
    if (native_picture_hold && F.width) return;          /* (a screen being set up in view: the last picture stays, hal_native.c) */
    if (w > 320) w = 320;
    if (h > 240) h = 240;
    const mdrt_vdp *vdp = mdrt_get_vdp(F.m);
    int square = square_frame(vdp);                       /* (square pixels: the rink's screens 240 tall, as wide as a 4:3 or 16:9 screen of
                                                          * square pixels: square.h) */
    int cd = 0;
    if (!square) {
        if (host.widescreen) vdp = compose_windows(vdp, &px, &pitch, w, h);   /* (16:9: the overlay windows keep their 4:3 gaps, wide.c) */
        compose_layers(vdp, px, pitch, pic, w, h);           /* (every layer of ours, as the tests' pictures have them: compose.c) */
        cd = w <= 320 && h <= 224 && segacd_present(pic, w, h);   /* (the Sega CD's opening screens, when they are on) */
        if (cd) { w = 320; h = 224; }
    }
    SDL_LockMutex(F.lock);
    F.wide = host.widescreen;
    F.square = square;
    rules_widescreen(host.widescreen);           /* (the wide rink from the next power on: rules.c) */
    if (square) { w = square_compose(vdp, F.wide, pic, F.picture, WIDE_MAX_W, &vdp); h = 240; }
    else if (F.wide) w = wide_frame(vdp, pic, w, h, 320, F.picture, WIDE_MAX_W, cd);   /* (the sides: wide.c) */
    else if (!cd && native_net_on() && (wide_rink_frame(w) || wide_hor_frame(w))) w = wide_crop(mdrt_get_vdp(F.m), pic, h, 320, F.picture, WIDE_MAX_W);   /* (a 16:9 player's wide rink, here 4:3) */
    else for (int y = 0; y < h; y++) memcpy(F.picture + y * WIDE_MAX_W, pic + y * 320, (size_t)w * 4);
    if (!square && !cd) w = deluxetitle_present(vdp, F.picture, WIDE_MAX_W, w, h, F.wide);   /* (the Title page's Deluxe Edition: deluxetitle.c) */
    w = ext_present(vdp, F.picture, WIDE_MAX_W, w, h, F.wide);   /* (an extension's screens over the whole picture: native/ext.h) */
    {   /* a new picture width (the 320-wide screens and the 256-wide ones, or the wide rink's: the window's shape changes): the old picture
         * fades out first, then black while the game's own picture is still fading out (no flash of it back), then the new one fades in,
         * so the shape never changes under a picture that is showing */
        enum { FADE = 15, STEADY = 6 };
        static uint32_t last[WIDE_MAX_W * 240];
        static int last_w, last_h, out, in, dark, still;
        static long prev;
        if (SDL_AtomicCAS(&after_movie, 1, 0)) last_w = 0, out = in = dark = 0;   /* (the movie's end is the old picture now: without this
                                                          * the screen before the movie came back and faded out through black, then the next
                                                          * faded in: Abdul 2026-12-05 "i still see the ea sports sega cd graphic after ... a black screen") */
        if (last_w && (w != last_w || h != last_h) && !out && !dark && !native_net_on()) {   /* (or height: square pixels' 240 lines) */
            long sum = 0;
            for (int y = 0; y < last_h; y += 4)
                for (int x = 0; x < last_w; x += 4) { uint32_t c = last[y * WIDE_MAX_W + x]; sum += (c >> 16 & 255) + (c >> 8 & 255) + (c & 255); }
            if (sum / ((last_h / 4 + 1) * (last_w / 4 + 1)) > 24) out = FADE, in = FADE;   /* (a picture already black needs no fade) */
            SDL_AtomicSet(&screen_changed, 1);        /* (another screen: a click held from the last one is not this one's; the window's loop) */
        }
        if (out || dark) {
            long sum = 0, n = 0;                      /* (the game's picture now: dark, or no longer getting darker, ends the black) */
            for (int y = 0; y < h; y += 4)
                for (int x = 0; x < w; x += 4, n++) { uint32_t c = F.picture[y * WIDE_MAX_W + x]; sum += (c >> 16 & 255) + (c >> 8 & 255) + (c & 255); }
            sum = n ? sum / n : 0;
            if (out) {                                /* the old picture, darker each frame */
                if (!--out) dark = 1, still = 0, prev = sum;
                for (int y = 0; y < last_h; y++)
                    for (int x = 0; x < last_w; x++) {
                        uint32_t c = last[y * WIDE_MAX_W + x];
                        F.picture[y * WIDE_MAX_W + x] = 0xFF000000u | ((c >> 16 & 255) * out / FADE) << 16 | ((c >> 8 & 255) * out / FADE) << 8 | (c & 255) * out / FADE;
                    }
                w = last_w; h = last_h;
            } else {
                still = sum < prev ? 0 : still + 1;
                prev = sum;
                if (sum <= 24 || still >= STEADY) dark = 0;
                else {                                /* black, in the old shape */
                    for (int y = 0; y < last_h; y++)
                        for (int x = 0; x < last_w; x++) F.picture[y * WIDE_MAX_W + x] = 0xFF000000u;
                    w = last_w; h = last_h;
                }
            }
        }
        if (!out && !dark) {
            for (int y = 0; y < h; y++) memcpy(last + y * WIDE_MAX_W, F.picture + y * WIDE_MAX_W, (size_t)w * 4);
            last_w = w; last_h = h;
            if (in) {                                 /* the new one, brighter each frame */
                in--;
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; x++) {
                        uint32_t c = F.picture[y * WIDE_MAX_W + x];
                        F.picture[y * WIDE_MAX_W + x] = 0xFF000000u | ((c >> 16 & 255) * (FADE - in) / FADE) << 16 | ((c >> 8 & 255) * (FADE - in) / FADE) << 8 | (c & 255) * (FADE - in) / FADE;
                    }
            }
        }
    }
    F.width = w;
    F.height = h;
    {   static int trace = -1;                       /* (test aid NHL94_FRAMELOG: each picture's width and brightness, as shown) */
        if (trace < 0) trace = getenv("NHL94_FRAMELOG") != NULL;
        if (trace) {
            long sum = 0, n = 0;
            for (int y = 0; y < h; y += 2)
                for (int x = 0; x < w; x += 3, n++) { uint32_t c = F.picture[y * WIDE_MAX_W + x]; sum += (c >> 16 & 255) + (c >> 8 & 255) + (c & 255); }
            fprintf(stderr, "present: frame %ld w %d lum %ld\n", native_frames(), w, n ? sum / n : 0);
        }
    }
    SDL_AtomicSet(&F.fresh, 1);
    SDL_UnlockMutex(F.lock);
}

static void audio(void *user, const int16_t *samples, int frames)
{
    (void)user;
    if (!F.dev || hold_state) { sfxall_mix(NULL, frames, F.rate); return; }
    static int32_t wide[2 * 4096];
    static int16_t mixed[2 * 4096];
    static mixbus_limiter limiter;
    if (frames > 0 && frames <= 4096) {                 /* (the Sega CD disc's music and crowd, when they play) */
        for (int i = 0; i < 2 * frames; i++) wide[i] = samples[i];   /* (summed in 32 bits, limited once: native/mixbus.c) */
        segacd_mix(wide, frames, F.rate);
        sfxall_mix(wide, frames, F.rate);
        ext_mix(wide, frames, F.rate);                    /* (an extension's sound: native/ext.h) */
        mixbus_limit(&limiter, wide, mixed, frames, F.rate);
        samples = mixed;
    }
    SDL_QueueAudio(F.dev, samples, (Uint32)frames * 4);
    if (++F.queued == SQUEUE) SDL_PauseAudioDevice(F.dev, 0);
}

static int frame_wait(void *user)
{
    (void)user;
    if (++F.waits % 300 == 0) sram_save();
    while (hold_state && !ending()) SDL_Delay(5);
    if (F.dev) {
        if (F.queued >= SQUEUE) {
            Uint32 enough = (Uint32)(SQUEUE * F.rate / 60 * 4);
            while (SDL_GetQueuedAudioSize(F.dev) > enough && !ending()) SDL_Delay(1);
        }
        F.next_tick = 0;
    } else {                                           /* no sound: the console's clock */
        uint64_t freq = SDL_GetPerformanceFrequency(), now = SDL_GetPerformanceCounter();
        uint64_t period = freq * mdrt_frame_mclks(F.m) / mdrt_master_clock(F.m);
        if (!F.next_tick || now > F.next_tick + period * 4) F.next_tick = now;
        F.next_tick += period;
        while ((now = SDL_GetPerformanceCounter()) < F.next_tick && !ending()) {
            uint64_t ms = (F.next_tick - now) * 1000 / freq;
            if (ms > 1) SDL_Delay((Uint32)(ms - 1));
        }
    }
    return ending();
}

void (*frontend_script)(void *m, uint16_t *b);
static uint16_t replay_mouse_pad(int k);
static void input(void *user, uint16_t b[MDRT_PADS])
{
    (void)user;
    if (frontend_script) frontend_script(F.m, b);     /* (a test's pads; the replay's mouse on top) */
    else for (int p = 0; p < MDRT_PADS; p++) b[p] = (uint16_t)SDL_AtomicGet(&F.buttons[p]);
    for (int p = 0; p < MDRT_PADS; p++) b[p] |= replay_mouse_pad(p);
    ext_pads(b, MDRT_PADS);                             /* (an extension's: native/ext.h) */
}

static int idle(void *user)
{
    (void)user;
    SDL_Delay(1);
    return ending();
}

static int game_thread(void *user)
{
    (void)user;
    if (!F.session) sram_load();
    F.game(F.m, F.user);
    if (!F.session) sram_save();
    SDL_AtomicSet(&F.done, 1);
    return 0;
}

static int start_game(void)
{
    const char *save;
    F.m = mdrt_new(F.cfg);
    if (!F.m) return 0;
    mdrt_pads_set_adaptor(mdrt_get_pads(F.m), F.session ? (native_net_four_way() ? MDRT_ADAPTOR_EA4WAY : MDRT_ADAPTOR_NONE) : F.adaptor);
    if (F.o->options_use && F.opt_values) F.o->options_use(F.opt_values, F.user);
    save = F.o->sram_file ? F.o->sram_file(F.user) : NULL;
    snprintf(F.sram_file, sizeof F.sram_file, "%s", F.session ? "" : save ? save : F.o->sram_path ? F.o->sram_path : "");
    if (F.o->sram_size) {                                 /* (another save of another size: the season's) */
        size_t n = F.o->sram_size(F.user);
        if (n && n <= MDRT_SRAM_MAX) mdrt_get_sram(F.m)->size = n;
    }
    F.thread = SDL_CreateThread(game_thread, "game", NULL);
    if (!F.thread) { mdrt_free(F.m); F.m = NULL; }
    return F.thread != NULL;
}

/* ---- the window ---- */

static void wide_rows_sync(void);
static const uint32_t *hook_frame(int *w, int *h)
{
    wide_rows_sync();
    ext_frame();                                        /* (an extension's rows kept in step: native/ext.h) */
    SDL_LockMutex(F.lock);
    memcpy(F.shown, F.picture, sizeof F.shown);
    *w = F.width > 0 ? F.width : 320;
    *h = F.height > 0 ? F.height : 224;
    SDL_UnlockMutex(F.lock);
    {                                                   /* the picture's rows are WIDE_MAX_W apart; give them packed */
        static uint32_t packed[WIDE_MAX_W * 240];
        for (int y = 0; y < *h; y++) memcpy(packed + y * *w, F.shown + y * WIDE_MAX_W, (size_t)*w * 4);
        return packed;
    }
}

/* a widescreen picture is 5 / 4 as wide as the 4:3 one, whatever its width (wide.h) */
static void hook_wide(int *num, int *den)
{
    if (F.square) { *num = F.width > 0 ? F.width : 320; *den = 320; }   /* (square pixels: 320 x 240 is 4:3, 426 x 240 16:9) */
    else if (F.wide) { *num = 5; *den = 4; }
}
static int hook_captures(void) { return ob_pads_setup_active() || ob_pads_sides_active(); }
static void hook_raw_key(int sc) { ob_pads_setup_key(sc); }
static void hook_raw_button(int slot, int b) { ob_pads_setup_button(slot, b); }
/* Input > Controllers: the Controls window where this build has it (Windows: controls_win.c), else Overbar's controller setup screen */
static void controls_apply(void);
static const controls_cfg controls = { buttons, BUTTONS, pads_get, pads_set, controls_apply };
static ob_pads_cfg pads_cfg;
static void controls_apply(void)
{
    settings_write();
    controls_mouse(&controls, pads_cfg.mouse_btn);
    ob_pads_reload(&pads_cfg);                            /* (the players keep their controllers) */
}
static void controls_window(void)
{
    void *parent = NULL;
#ifdef _WIN32
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (ob_plat_window() && SDL_GetWindowWMInfo(ob_plat_window(), &info) && info.subsystem == SDL_SYSWM_WINDOWS) parent = info.info.win.window;
#endif
    if (!controls_open(&controls, parent)) ob_pads_setup_open(-1);
}
static int hook_action(int id) { if (id == OB_ID_CONTROLLERS) controls_window(); return 1; }
/* ---- the mouse in the instant replay (replaymouse.h): its own gestures there, not Overbar's mouse pad (quiet while the replay runs) ---- */
static SDL_Rect pic_dst;                              /* where the picture was drawn in the window (the last draw) */
static SDL_atomic_t rm_pad_at;                        /* the pad the gestures' buttons go to (F.buttons' index; an online session's local pad) */
static int replay_mouse_on(void) { return native_in_replay() && !host.overlay_open && !ob_screen_up() && !hook_captures(); }
static int replay_direct(void) { return !F.session && !native_net_on(); }   /* (camera moves are not pad input: not online) */
/* window points to picture pixels from the picture's middle (as Overbar's menu pointer reads them) */
static void replay_point(int wx, int wy, int *x, int *y)
{
    int w = F.width > 0 ? F.width : 320, h = F.height > 0 ? F.height : 224;
    *x = pic_dst.w > 0 ? (int)((long)(wx - pic_dst.x) * w / pic_dst.w) - w / 2 : 0;
    *y = pic_dst.h > 0 ? (int)((long)(wy - pic_dst.y) * h / pic_dst.h) - h / 2 : 0;
}
static void fight_cheat_key(const SDL_Event *e);
static int hook_event(const SDL_Event *e)
{
    int x, y;
    fight_cheat_key(e);
    if (!replay_mouse_on()) return 0;
    Uint32 now = SDL_GetTicks();
    int banner = native_replay_banner(), direct = replay_direct();
    switch (e->type) {
    case SDL_MOUSEBUTTONDOWN: replay_point(e->button.x, e->button.y, &x, &y); rm_down(e->button.button, x, y, now, banner, direct); break;
    case SDL_MOUSEBUTTONUP: replay_point(e->button.x, e->button.y, &x, &y); rm_up(e->button.button, x, y, now); break;
    case SDL_MOUSEMOTION: replay_point(e->motion.x, e->motion.y, &x, &y); rm_motion(x, y, now, banner, direct); break;
    case SDL_MOUSEWHEEL: rm_wheel(e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e->wheel.y : e->wheel.y, banner); break;
    default: break;
    }
    return 0;                                         /* (Overbar sees them too: its mouse pad is quiet in the replay) */
}
/* the game's thread: the gestures' buttons, on the pad they go to */
static uint16_t replay_mouse_pad(int k)
{
    return native_in_replay() && k == SDL_AtomicGet(&rm_pad_at) ? rm_pad(native_replay_entries, native_replay_passes) : 0;
}

/* test aid NHL94_TEST_MOUSE="MS:EVENT ...": mouse events pushed as SDL events (the road real ones take), MS after the instant replay
 * began. EVENT: move:X,Y (picture pixels from its top left), player:N (to sort object N's middle; -1: the first in the picture), ldown, lup, rdown, rup, x1 (down and up), wheel:N (plus: up).
 * Each one, and every 250 ms in the replay, logs "TEST mouse" with the replay's camera to stderr (replaycam_state) */
static void test_mouse_tick(void)
{
    static const char *s;
    static int init, wx, wy;
    static Uint32 t0, last_log;
    const char *spec = getenv("NHL94_TEST_MOUSE");
    if (!spec) return;
    static Uint32 first;
    if (!init) { init = 1; s = spec; first = SDL_GetTicks(); }
    Uint32 now = SDL_GetTicks();
    if (!native_in_replay()) { if (t0) fprintf(stderr, "TEST mouse t=%u: the replay is over\n", (unsigned)(now - t0)); t0 = 0; return; }
    if (!t0) { t0 = now; fprintf(stderr, "TEST mouse: the replay began %u ms after the first frame of the window\n", (unsigned)(now - first)); }
    char line[200], what[40];
    while (s && *s) {
        char *end;
        unsigned at = (unsigned)strtoul(s, &end, 10);
        if (*end != ':' || now - t0 < at) break;
        int n = 0;
        s = end + 1;
        while (*s && *s != ' ' && n < 39) what[n++] = *s++;
        what[n] = 0;
        while (*s == ' ') s++;
        SDL_Event e;
        SDL_zero(e);
        int px, py, w = F.width > 0 ? F.width : 320, h = F.height > 0 ? F.height : 224;
        if (sscanf(what, "player:%d", &px) == 1) {
            int who = px;
            for (int i = 0; who < 0 && i < 12; i++) {       /* (player:-1: the first player wholly in the picture) */
                replaycam_player_at(i, &px, &py);
                if (px > -w / 2 + 12 && px < w / 2 - 12 && py > -h / 2 + 24 && py < h / 2 - 12) who = i;
            }
            if (who < 0 || who > 11) who = 0;
            replaycam_player_at(who, &px, &py);
            px += w / 2; py += h / 2;
            fprintf(stderr, "TEST mouse player %d at %d,%d\n", who, px, py);
        }
        else if (sscanf(what, "move:%d,%d", &px, &py) != 2) px = -1;
        if (px >= 0 && (!strncmp(what, "move:", 5) || !strncmp(what, "player:", 7))) {
            int nx = pic_dst.x + px * pic_dst.w / w, ny = pic_dst.y + py * pic_dst.h / h;
            e.type = SDL_MOUSEMOTION; e.motion.x = nx; e.motion.y = ny; e.motion.xrel = nx - wx; e.motion.yrel = ny - wy;
            wx = nx; wy = ny;
        } else if (!strncmp(what, "wheel:", 6)) { e.type = SDL_MOUSEWHEEL; e.wheel.y = atoi(what + 6); }
        else {
            int b = what[0] == 'l' ? SDL_BUTTON_LEFT : what[0] == 'r' ? SDL_BUTTON_RIGHT : SDL_BUTTON_X1;
            e.type = strstr(what, "up") ? SDL_MOUSEBUTTONUP : SDL_MOUSEBUTTONDOWN;
            e.button.button = (Uint8)b; e.button.x = wx; e.button.y = wy; e.button.state = e.type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
            if (!strcmp(what, "x1")) { SDL_PushEvent(&e); e.type = SDL_MOUSEBUTTONUP; e.button.state = SDL_RELEASED; }
        }
        SDL_PushEvent(&e);
        replaycam_state(line, sizeof line);
        fprintf(stderr, "TEST mouse t=%u %s: %s\n", (unsigned)(now - t0), what, line);
    }
    if (now - last_log >= 250) { last_log = now; replaycam_state(line, sizeof line); fprintf(stderr, "TEST mouse t=%u: %s\n", (unsigned)(now - t0), line); }
}

/* a ticker highlight is the computer's game (StartHL2): no player of the mouse's, so no green arrow, the pointer hidden as in play (mouse
 * mode stays play for the moment of drawing only: ob_pads_mouse_draw still notes where the picture is) */
static void mouse_draw(const SDL_Rect *dst)
{
    int hl = (native_in_highlight() || (stars_rule_on() && stars_on())) && ob_pads_mouse_playing();   /* (and NHL 95 PC's three stars: no player
                                                         * of anyone's, c1playernum -1, so no arrow there either) */
    if (hl) ob_pads_mouse_mode(0);
    ob_pads_mouse_draw(dst);
    if (hl) ob_pads_mouse_mode(1);
}
static void hook_draw_over(const SDL_Rect *dst) { pic_dst = *dst; ob_pads_setup_draw(dst); mouse_draw(dst); }
static void hook_changed(void) { settings_write(); }
/* the game stopped, its save RAM and the settings written */
static void shutdown_game(void)
{
    SDL_AtomicSet(&F.quit, 1);
    SDL_AtomicSet(&F.stop, 1);
    for (int i = 0; F.thread && i < 200 && !SDL_AtomicGet(&F.done); i++) SDL_Delay(10);
    if (F.thread && SDL_AtomicGet(&F.done)) { SDL_WaitThread(F.thread, NULL); F.thread = NULL; }
    settings_write();
    if (F.dev) { SDL_CloseAudioDevice(F.dev); F.dev = 0; }
}

static void hook_quit(void) { native_net_window_leave(); shutdown_game(); }
/* (Windows) the menu bar is open, or the window is being dragged or sized: Windows runs its own loop in this thread, so the loop below
 * does not run, but the game's thread would play on unseen. It waits, silent, as for the overlay, and goes on when the loop ends.
 * Not online: a session keeps its pace with the other machine. */
static void hook_modal(int on)
{
    bar_hold = on && !F.session && !native_net_on();
    if (bar_hold) hold_state = 1;
}

/* ---- online play: the Online page (net.c's window sessions) ---- */

/* the k-th pad this machine plays: the window's pad k (its first players) */
static int test_press;                                /* (test aid NHL94_PRESS: the local pads press buttons by themselves) */
static uint16_t window_pad(int pad, int k)
{
    (void)pad;
    if (test_press) {
        static uint32_t x = 12345;
        static int n, b;
        if (n-- <= 0) { x = x * 1103515245u + 12345u; n = 5 + (int)(x >> 16) % 40; b = (int)(x >> 8) & 0xFFF; }
        return (uint16_t)(b & ~MDRT_PAD_START);
    }
    return k >= 0 && k < MDRT_PADS ? (uint16_t)(SDL_AtomicGet(&F.buttons[k]) | replay_mouse_pad(k)) : 0;
}

static int online_start(const ob_online *o, char *msg, int msg_size)
{
    mdrt_net_options n;
    mdrt_net_options_init(&n);
    n.on = 1;
    n.role = o->role;                                 /* (the same numbers: host, join, both) */
    snprintf(n.peer, sizeof n.peer, "%.95s", o->addr);
    n.port = (uint16_t)(o->port > 0 ? o->port : 0);
    n.delay = o->delay;
    snprintf(n.name, sizeof n.name, "%s", o->name[0] ? o->name : "Player");
    n.here = o->here > 0 ? o->here : 1;
    n.players = o->all > 0 ? o->all : 2;
    {
        const char *sim = getenv("NHL94_NETSIM");    /* (test aid) */
        if (sim) sscanf(sim, "%d,%d,%d", &n.sim[0], &n.sim[1], &n.sim[2]);
    }
    return native_net_window_start(&n, window_pad, msg, (size_t)msg_size);
}
static void online_leave(void) { native_net_window_leave(); }
static int online_status(char *line, int line_size) { return native_net_window_status(line, (size_t)line_size); }

/* ---- linking from the game (native.h native_link_*): an extension's Link screen asks on the game's thread, the window's acts ---- */
static SDL_atomic_t link_req;                         /* 1 start link_o, 2 leave */
static SDL_SpinLock link_lock;
static ob_online link_o;
static char link_line[200];
static int link_state;                                /* 0 none, 1 on the way or playing, -1 the last failed */
int native_link_start(int role, const char *addr, int port, const char *name, char *msg, size_t size)
{
    if (!F.m || F.session || native_net_on()) { snprintf(msg, size, "%s", !F.m ? "No window: use --host / --join" : "Already linked"); return -1; }
    SDL_AtomicLock(&link_lock);
    link_o = host.online;                             /* (the Online page's delay and players) */
    link_o.role = role;
    snprintf(link_o.addr, sizeof link_o.addr, "%s", addr ? addr : "");
    if (port > 0) link_o.port = port;
    if (name && name[0]) snprintf(link_o.name, sizeof link_o.name, "%s", name);
    if (link_o.delay <= 0) link_o.delay = 2;
    if (link_o.here <= 0) link_o.here = 1;
    if (link_o.all <= 0) link_o.all = 2;
    link_state = 1;
    snprintf(link_line, sizeof link_line, "%s", role ? "Connecting..." : "Waiting for the other computer...");
    SDL_AtomicUnlock(&link_lock);
    SDL_AtomicSet(&link_req, 1);
    msg[0] = 0;
    return 0;
}
int native_link_status(char *line, size_t size)
{
    SDL_AtomicLock(&link_lock);
    int s = link_state;
    snprintf(line, size, "%s", link_line);
    SDL_AtomicUnlock(&link_lock);
    return s;
}
void native_link_leave(void) { SDL_AtomicSet(&link_req, 2); }
void native_link_name(char *name, size_t size, char *addr, size_t asize, int *port)
{
    snprintf(name, size, "%s", host.online.name);
    if (addr) snprintf(addr, asize, "%s", host.online.addr);
    if (port) *port = host.online.port > 0 ? host.online.port : 41994;
}
void native_link_lan(char *out, size_t size)        /* (a UDP socket "connected" to a public address: no packet sent, the route's own address) */
{
    out[0] = 0;
#ifdef _WIN32
    WSADATA wd;
    if (WSAStartup(MAKEWORD(2, 2), &wd)) return;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == INVALID_SOCKET) { WSACleanup(); return; }
#else
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return;
#endif
    struct sockaddr_in a, me;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    a.sin_addr.s_addr = htonl(0x08080808u);
    socklen_t n = sizeof me;
    if (connect(s, (struct sockaddr *)&a, sizeof a) == 0 && getsockname(s, (struct sockaddr *)&me, &n) == 0) {
        uint32_t ip = ntohl(me.sin_addr.s_addr);
        if (ip) snprintf(out, size, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255);
    }
#ifdef _WIN32
    closesocket(s);
    WSACleanup();
#else
    close(s);
#endif
}
static void link_tick(void)                           /* (the window's thread, each pass) */
{
    int r = SDL_AtomicSet(&link_req, 0);
    char msg[200] = "";
    if (r == 2) { online_leave(); SDL_AtomicLock(&link_lock); link_state = 0; link_line[0] = 0; SDL_AtomicUnlock(&link_lock); return; }
    if (r == 1) {
        ob_online o;
        SDL_AtomicLock(&link_lock); o = link_o; SDL_AtomicUnlock(&link_lock);
        if (o.port > 0) host.online.port = o.port;    /* (kept as the page's: its ini) */
        if (o.name[0]) snprintf(host.online.name, sizeof host.online.name, "%s", o.name);
        if (o.role && o.addr[0]) snprintf(host.online.addr, sizeof host.online.addr, "%s", o.addr);
        if (getenv("NHL94_LINK_TRACE")) fprintf(stderr, "link: start role %d addr '%s' port %d name '%s' delay %d here %d all %d\n", o.role, o.addr, o.port, o.name, o.delay, o.here, o.all);
        if (online_start(&o, msg, sizeof msg)) {
            SDL_AtomicLock(&link_lock); link_state = -1; snprintf(link_line, sizeof link_line, "%s", msg); SDL_AtomicUnlock(&link_lock);
        }
        return;
    }
    if (link_state == 1) {
        char line[200];
        int on = online_status(line, sizeof line);
        SDL_AtomicLock(&link_lock);
        if (line[0] && strcmp(line, link_line) && getenv("NHL94_LINK_TRACE")) fprintf(stderr, "link: %s\n", line);
        if (line[0]) snprintf(link_line, sizeof link_line, "%s", line);
        if (!on && !native_net_on()) link_state = -1;
        SDL_AtomicUnlock(&link_lock);
    }
}

/* test aid: NHL94_ONLINE=host|join arms a session on 127.0.0.1 (NHL94_PORT, default 41994) as the Online page
 * would; NHL94_QUIT_AFTER=SECONDS closes the window then; NHL94_PRESS=1 has the local pads press buttons by
 * themselves; NHL94_NETSIM=MS,MS,% a bad link; each new status line goes to stderr */
static Uint32 test_quit_at;
static void test_aid_arm(void)
{
    const char *r = getenv("NHL94_ONLINE"), *port = getenv("NHL94_PORT"), *q = getenv("NHL94_QUIT_AFTER");
    if (q && atoi(q) > 0) test_quit_at = SDL_GetTicks() + (Uint32)atoi(q) * 1000u;
    if (!r || (strcmp(r, "host") && strcmp(r, "join"))) return;
    test_press = getenv("NHL94_PRESS") != NULL;
    ob_online o;
    char msg[200];
    memset(&o, 0, sizeof o);
    snprintf(o.name, sizeof o.name, "%s", r);
    o.role = strcmp(r, "host") ? 1 : 0;
    snprintf(o.addr, sizeof o.addr, "127.0.0.1");
    o.port = port && atoi(port) > 0 ? atoi(port) : 41994;
    o.delay = 2;
    o.here = 1;
    o.all = 2;
    if (online_start(&o, msg, sizeof msg)) fprintf(stderr, "NHL94_ONLINE: %s\n", msg);
}
static void test_aid_tick(void)
{
    static char last[160];
    char line[160];
    if (getenv("NHL94_ONLINE")) {
        online_status(line, sizeof line);
        if (strcmp(line, last)) { fprintf(stderr, "online: %s\n", line); snprintf(last, sizeof last, "%s", line); }
    }
    if (test_quit_at && SDL_TICKS_PASSED(SDL_GetTicks(), test_quit_at)) SDL_AtomicSet(&F.quit, 1);
}

/* the console powered on again (the game on its thread anew): for a session's match (session), or
 * for a new roster set */
static void restart_console(int session)
{
    SDL_AtomicSet(&F.stop, 1);
    for (int i = 0; F.thread && i < 300 && !SDL_AtomicGet(&F.done); i++) SDL_Delay(10);
    if (!SDL_AtomicGet(&F.done)) { fprintf(stderr, "netplay: the game did not stop for the session\n"); native_net_window_leave(); SDL_AtomicSet(&F.stop, 0); return; }
    SDL_WaitThread(F.thread, NULL);
    F.thread = NULL;
    mdrt_free(F.m);
    F.m = NULL;
    SDL_AtomicSet(&F.stop, 0);
    SDL_AtomicSet(&F.done, 0);
    F.session = session;
    segacd_set_session(session);
    if (F.dev) { SDL_ClearQueuedAudio(F.dev); SDL_PauseAudioDevice(F.dev, 1); F.queued = 0; }
    if (!start_game()) { fprintf(stderr, "the game could not start\n"); SDL_AtomicSet(&F.quit, 1); }
}

static ob_host host;

/* ---- the overlay's Game page: the Sega CD's changes to the game, each off (the cartridge's) or on ----
 * Each row is a rule (src/rules.h RULE_CD_*), kept in overbar.ini (game_cd_...) and in settings.ini
 * (rules.cd_...). A change plays from the next frame (the rules are in every state); in an online
 * session the host's rules hold, so a change there waits for the session's end. */
static const char *const cd_off_on[2] = { "off", "on" }, *const cd_intro_from[2] = { "off", "Sega CD" };
static const char *game_help[192];              /* the Game page's description lines (ob_game_set_help) */
static const struct { int rule; const char *key; int group; } cd_rows[] = {
    { RULE_CD_SKATING, "cd_skating", 1 }, { RULE_CD_CORNERS, "cd_corners", 1 }, { RULE_CD_PSBOX, "cd_penalty_shot_box", 1 },
    { RULE_CD_PASSWORD, "cd_password", 1 }, { RULE_CD_CLEARSHOT, "cd_clear_shots", 1 }, { RULE_CD_COLOURS, "cd_colours", 1 },
    { RULE_CD_SOUNDS, "cd_sounds", 1 }, { RULE_CD_SONGS, "cd_songs", 1 }, { RULE_CD_PERIOD_END, "cd_period_end", 1 },
    { RULE_FIGHT, "fighting", 4 },                       /* (NHL 93's fighting) */
    { RULE_FIGHT_RATINGS, "fight_ratings", 4 },          /* (the fighters' ratings from NHLPA 93 and NHL 96 PC) */
    { RULE_FAKESHOT, "fake_shot", 4 },                   /* (NHL 95 Genesis's moves: mods/moves/moves.c; an extension may add choices) */
    { RULE_DROPPASS, "drop_pass", 4 },
    { RULE_TICKER_HL, "ticker_highlights", 4 },          /* (the other games' highlights from the pregame: mods/ticker/ticker.c) */
    { RULE_WEIGHT_FIX, "weight_fix", 4 },                /* (the weight bug fix: a check's weights summed in full, src/collide.c CheckWeightOdds) */
    { RULE_PAD_EXTRA, "extra_buttons", 4 },              /* (extra buttons beyond A, B, C and Start: mods/extrabuttons/padx.c; the Controls window maps them) */
    { RULE_SEASON, "season_mode", 0 },                   /* (NHL 95's season mode: mods/season_*.c, its own save file) */
    { RULE_SHOTBLOCK, "shot_block", 4 },                 /* (NHL 95's shot blocks: mods/moves/moves.c) */
    { RULE_ARENAS, "arena_rinks", 4 },                   /* (the old arenas' shorter rinks: mods/arenas/arenas.c) */
    { RULE_LINES, "lines", 4 },                          /* (3 lines, or NHL 95 PC's 4: mods/fourlines/lines4.c) */
    { RULE_CPU, "cpu_opponent", 4 },                     /* (how the computer plays: mods/cpu/cpu.c; an extension may add choices) */
    { RULE_SCORE92, "score_box", 4 },                    /* (NHL 92's score box: mods/scorebox92/scorebox92.c) */
    { RULE_PCSPRITES, "pc_sprites", 3 },                 /* (NHL 95 PC's pictures in jersey templates: mods/pcsprites/pcsprites.c, the ROM's pcsprites) */
    /* NOSE4Web's number settings (src/rules.h RULE_N4W_*; the ROM's nose4webgoalie, -energy, -penaltytime, -linebox, -hotcold) */
    { RULE_N4W_GOALIE_HOLD, "n4w_goalie_hold", 1 }, { RULE_N4W_GOALIE_DIVE, "n4w_goalie_dive", 1 },
    { RULE_N4W_GOALIE_WIDTH, "n4w_goalie_width", 1 }, { RULE_N4W_GOALIE_OUT, "n4w_goalie_out", 1 }, { RULE_N4W_GOALIE_LINE, "n4w_goalie_line", 1 },
    { RULE_N4W_DRAIN, "n4w_drain", 1 }, { RULE_N4W_RECOVERY, "n4w_recovery", 1 }, { RULE_N4W_BURST_COST, "n4w_burst_cost", 1 },
    { RULE_N4W_BURST_PUSH, "n4w_burst_push", 1 }, { RULE_N4W_TURN, "n4w_turn", 1 },
    { RULE_N4W_PENALTY_SECONDS, "n4w_penalty_seconds", 1 }, { RULE_N4W_LINE_BOX, "n4w_line_box", 1 }, { RULE_N4W_HOT_COLD, "n4w_hot_cold", 1 },
    { RULE_N4W_GOALIE_DELAY, "n4w_goalie_delay", 1 }, { RULE_N4W_STAMINA, "n4w_stamina", 1 }, { RULE_N4W_SKATE_DRAIN, "n4w_skate_drain", 1 },
    { RULE_N4W_PUCK_FRICTION, "n4w_puck_friction", 1 }, { RULE_N4W_BASE_WEIGHT, "n4w_base_weight", 1 },
    { RULE_N4W_REFEREES, "n4w_referees", 1 }, { RULE_N4W_DELAYED_CALLS, "n4w_delayed_calls", 1 }, { RULE_N4W_SHOOTOUT_SC1, "n4w_shootout_sc1", 1 },
    { RULE_N4W_HIT_ENERGY, "n4w_hit_energy", 1 }, { RULE_N4W_HOLD_ENERGY, "n4w_hold_energy", 1 }, { RULE_N4W_INJURIES, "n4w_injuries", 1 },
    { RULE_N4W_RESTED_LINES, "n4w_rested_lines", 1 }, { RULE_N4W_CLUTCH, "n4w_clutch", 1 }, { RULE_N4W_CHOPPY_ICE, "n4w_choppy_ice", 1 },
    { RULE_N4W_REAL_TIME, "n4w_real_time", 1 },
    { RULE_N4W_INSTIGATOR, "n4w_instigator", 1 }, { RULE_N4W_FIGHT_LIMIT, "n4w_fight_limit", 1 }, { RULE_N4W_FIGHT_INJURIES, "n4w_fight_injuries", 1 },
    { RULE_N4W_FIGHT_SECONDS, "n4w_fight_seconds", 1 }, { RULE_N4W_FIGHTS_FOUR, "n4w_fights_four", 1 }, { RULE_N4W_FIGHT_MOMENTUM, "n4w_fight_momentum", 1 },
    { RULE_N4W_INJURY_NAMES, "n4w_injury_names", 1 }, { RULE_N4W_SHOOTOUT_INJ, "n4w_shootout_injured", 1 },
    { RULE_N4W_OT_SKATERS, "n4w_ot_skaters", 1 }, { RULE_N4W_OT_LENGTH, "n4w_ot_length", 1 },
    /* the difficulty ladder (mods/difficulty/difficulty.c, the ROM's difficulty): Difficulty, its add-ons, then the Custom rows */
    { RULE_DIFFICULTY, "difficulty", 4 },
    { RULE_DF_CATCHUP, "df_catchup", 4 },
    { RULE_DF_AUTO, "df_auto", 4 },
    { RULE_DF_REF, "df_ref", 4 },
    { RULE_DF_SCALE, "df_scale", 4 },
    { RULE_DF_CUSTOM0 + 0, "df_custom_cpu_offence", 4 },
    { RULE_DF_CUSTOM0 + 1, "df_custom_cpu_defence", 4 },
    { RULE_DF_CUSTOM0 + 2, "df_custom_cpu_goalie", 4 },
    { RULE_DF_CUSTOM0 + 3, "df_custom_cpu_speed", 4 },
    { RULE_DF_CUSTOM0 + 4, "df_custom_your_offence", 4 },
    { RULE_DF_CUSTOM0 + 5, "df_custom_your_defence", 4 },
    { RULE_DF_CUSTOM0 + 6, "df_custom_your_goalie", 4 },
    { RULE_DF_CUSTOM0 + 7, "df_custom_your_speed", 4 },
    { RULE_DF_CUSTOM0 + 8, "df_custom_cpu_shoots", 4 },
    { RULE_DF_CUSTOM0 + 9, "df_custom_cpu_hits", 4 },
    { RULE_DF_CUSTOM0 + 10, "df_custom_cpu_reacts", 4 },
    { RULE_DF_CUSTOM0 + 11, "df_custom_cpu_stars", 4 },
    { RULE_DF_RATE0 + 0, "df_rate_cpu_agility", 4 },
    { RULE_DF_RATE0 + 1, "df_rate_cpu_speed", 4 },
    { RULE_DF_RATE0 + 2, "df_rate_cpu_off_aware", 4 },
    { RULE_DF_RATE0 + 3, "df_rate_cpu_def_aware", 4 },
    { RULE_DF_RATE0 + 4, "df_rate_cpu_shot_power", 4 },
    { RULE_DF_RATE0 + 5, "df_rate_cpu_checking", 4 },
    { RULE_DF_RATE0 + 6, "df_rate_cpu_stickhandling", 4 },
    { RULE_DF_RATE0 + 7, "df_rate_cpu_shot_accuracy", 4 },
    { RULE_DF_RATE0 + 8, "df_rate_cpu_endurance", 4 },
    { RULE_DF_RATE0 + 9, "df_rate_cpu_shoot_pass", 4 },
    { RULE_DF_RATE0 + 10, "df_rate_cpu_passing", 4 },
    { RULE_DF_RATE0 + 11, "df_rate_your_agility", 4 },
    { RULE_DF_RATE0 + 12, "df_rate_your_speed", 4 },
    { RULE_DF_RATE0 + 13, "df_rate_your_off_aware", 4 },
    { RULE_DF_RATE0 + 14, "df_rate_your_def_aware", 4 },
    { RULE_DF_RATE0 + 15, "df_rate_your_shot_power", 4 },
    { RULE_DF_RATE0 + 16, "df_rate_your_checking", 4 },
    { RULE_DF_RATE0 + 17, "df_rate_your_stickhandling", 4 },
    { RULE_DF_RATE0 + 18, "df_rate_your_shot_accuracy", 4 },
    { RULE_DF_RATE0 + 19, "df_rate_your_endurance", 4 },
    { RULE_DF_RATE0 + 20, "df_rate_your_shoot_pass", 4 },
    { RULE_DF_RATE0 + 21, "df_rate_your_passing", 4 },
    { RULE_FADEHOLD, "fade_hold", 4 },                   /* (a face-off black until drawn: mods/fadehold/fadehold.c, the ROM's fadehold) */
    { RULE_MATCHUPSYNC, "matchup_sync", 4 },             /* (matchup pictures with their own colours at once: mods/matchupsync, the ROM's matchupsync) */
    { RULE_PENNAME, "pen_name", 4 },                     /* (the penalty line's long names shortened: mods/penname/penname.c, the ROM's penname) */
    { RULE_FACEOFF_PC, "faceoff_pc", 3 },                /* (the face off's close-up in the PC's jersey parts: mods/pcsprites/pcsprites.c, the ROM's pcsfaceoff) */
    { RULE_BENCHSTAFF, "bench_staff", 3 },               /* (the backup goalie on the benches: mods/pcsprites/pcsprites.c, the ROM's benchstaff) */
    { RULE_ICECREST, "ice_crest", 3 },                  /* (a roster set's centre ice: the ROM's expansion LEAGUE_CREST, mods/expansion/icefull.c) */
};
#define CD_N4WVAL 23                                       /* (RULE_N4W_GOALIE_HOLD, then the 37 after it, in src/rules.h's order) */
#define CD_ROWS ((int)(sizeof cd_rows / sizeof cd_rows[0]))
#define CD_FIGHT 9                                        /* (RULE_FIGHT) */
#define CD_FIGHTRATE 10                                    /* (RULE_FIGHT_RATINGS) */
#define CD_FAKESHOT 11                                     /* (RULE_FAKESHOT, then RULE_DROPPASS) */
#define CD_TICKER 13                                       /* (RULE_TICKER_HL) */
#define CD_WEIGHT 14                                       /* (RULE_WEIGHT_FIX) */
#define CD_EXTRABTN 15                                     /* (RULE_PAD_EXTRA) */
#define CD_SEASON 16                                       /* (RULE_SEASON) */
#define CD_SHOTBLOCK 17                                    /* (RULE_SHOTBLOCK) */
#define CD_ARENAS 18                                       /* (RULE_ARENAS) */
#define CD_LINES 19                                        /* (RULE_LINES) */
#define CD_CPU 20                                          /* (RULE_CPU) */
#define CD_SCORE92 21                                      /* (RULE_SCORE92) */
#define CD_PCSPRITES 22                                    /* (RULE_PCSPRITES) */
#define CD_ICECREST (CD_ROWS - 1)                          /* (RULE_ICECREST: cd_rows' last) */
#define CD_BENCHSTAFF (CD_ROWS - 2)                        /* (RULE_BENCHSTAFF: just before it) */
#define CD_FACEOFFPC (CD_ROWS - 3)                         /* (RULE_FACEOFF_PC: just before that) */
#define CD_PENNAME (CD_ROWS - 4)                           /* (RULE_PENNAME: and before that) */
#define CD_MATCHUPSYNC (CD_ROWS - 5)                       /* (RULE_MATCHUPSYNC: and before that) */
#define CD_FADEHOLD (CD_ROWS - 6)                          /* (RULE_FADEHOLD: and before that) */
#define CD_DF_ROWS 39                                      /* (the difficulty ladder's rows, just before RULE_FADEHOLD's) */
#define CD_DIFFICULTY (CD_FADEHOLD - CD_DF_ROWS)           /* (RULE_DIFFICULTY, then RULE_DF_CATCHUP, _AUTO, _REF) */
#define CD_DF_AUTO (CD_DIFFICULTY + 2)
#define CD_DF_CUSTOM0 (CD_DIFFICULTY + 5)                  /* (the Custom rows: RULE_DF_CUSTOM0 ..., then RULE_DF_RATE0 ...) */
#define CD_DF_RATE0 (CD_DF_CUSTOM0 + 12)
#define CD_ROSTERS CD_ROWS                                /* (the roster set: the cartridge's, or a built-in one, list entries 1-3) */
#define CD_MUSIC (CD_ROWS + 1)                            /* (this machine's sound only: the disc's music, its crowd bed) */
#define CD_CROWD (CD_ROWS + 2)
#define CD_SFX (CD_ROWS + 3)
#define CD_VOICE (CD_ROWS + 4)
#define CD_SCREENS (CD_ROWS + 5)
#define CD_TITLE (CD_ROWS + 6)
#define CD_INTRO (CD_ROWS + 7)
#define CD_DEDITHER (CD_ROWS + 8)
#define CD_SMOOTH (CD_ROWS + 9)
#define CD_COLOUR (CD_ROWS + 10)
#define CD_MOVIELOOK (CD_ROWS + 11)                        /* (the movie's scaling: the game's or its own, Overbar's host.movie_own, also on Scaling (Movie)) */
#define CD_PHOTOS (CD_ROWS + 12)
#define CD_CAREER (CD_ROWS + 13)
#define CD_PCPHOTOS (CD_ROWS + 14)                        /* (the cartridge's photos in colour, from the player's PC files: cardcolor.c) */
#define CD_WHITEICE (CD_ROWS + 15)                         /* (white ice: group 4) */
#define CD_WIDESCREEN (CD_ROWS + 16)                      /* (the picture 4:3 or 16:9: Overbar's host.widescreen, also on its Scaling page) */
#define CD_CROWD_CARTVOL (CD_ROWS + 17)                    /* (the three crowd beds: CD_CROWD is the cartridge's, then each bed's volume) */
#define CD_CROWD_CD (CD_ROWS + 18)
#define CD_CROWD_CDVOL (CD_ROWS + 19)
#define CD_SPLIT (CD_ROWS + 20)                          /* (the movie's 50/50 demo: the disc's own left, the enhanced right) */
#define CD_FIGHTCHEAT (CD_ROWS + 21)                      /* (debug: typing FIGHT makes the next check a fight; offline only) */
#define CD_ROSTERMENU (CD_ROWS + 22)                      /* (a Rosters line on the game's own setup menu: setup_rosters_line) */
#define CD_SFXALL (CD_ROWS + 23)                          /* (the Sound limit: the cartridge driver's 5 FM + 1 PCM channels and 8 track slots, or all sounds: sfxall.c) */
#define CD_DEBUGPER (CD_ROWS + 24)                       /* (debug: the period 5 or 30 seconds long; offline only: debugcodes.c) */
#define CD_ORGAN (CD_ROWS + 25)                          /* (the rink organ's source: the cartridge's FM songs, the Sega CD's tracks, or an extension's) */
#define CD_BOX (CD_ROWS + 26)                            /* (Box at start: Overbar's box (experimental) off, on the first launch or every launch) */
#define CD_BENCHFLOOR (CD_ROWS + 27)                    /* (the benches' and boxes' floors: the Genesis's or NHL 95 PC's greys, benchfloor.c) */
#define CD_RINKLINES (CD_ROWS + 28)                    /* (the rink markings: the cartridge's, solid or today's, rinklines.c) */
#define CD_NOSE (CD_ROWS + 29)                          /* (the NOSE4Web fixes: Off, Recommended, All or Custom; src/rules.h RULE_FIXES_1-3) */
#define CD_FIX0 (CD_ROWS + 30)                          /* (each fix's own row, FIX_x: shown while the NOSE4Web row is Custom) */
#define CD_BTNICONS (CD_FIX0 + FIX_COUNT)               /* (the buttons the screens name: Genesis, PlayStation, Xbox or the pad in use, btnicons.c) */
#define CD_SKINTONES (CD_BTNICONS + 1)                 /* (each player's face in his own skin tone: skintone.c; picture only) */
#define CD_FOFACES (CD_SKINTONES + 1)                  /* (the face-off close-up's faces: the cartridge's or NHL 95 PC's, mods/pcsprites/host; picture only) */
#define CD_SMOOTHFADE (CD_FOFACES + 1)                /* (fades in true colour, not the cartridge's steps: layers.c; picture only) */
#define CD_SB92COLOUR (CD_SMOOTHFADE + 1)              /* (the NHL 92 score box's logos: the Genesis's colours or full colour, mods/scorebox92/host; picture only) */
#define CD_OPTS (CD_SB92COLOUR + 1)
/* a section's "X of Y": a row counts as on when it is not the cartridge's (the Cartridge preset's value); the NOSE4Web row is
 * the switch for the fix rows below it, not counted */
static const signed char *page_cartridge;
static int page_counted(int index, int value)
{
    if (index == CD_NOSE) return -1;
    if (!page_cartridge || page_cartridge[index] < 0) return value != 0;
    return value != page_cartridge[index];
}
#define CROWD_VOLS 40                                     /* (the crowd volumes: 5% to 200% in steps of 5%) */
#define CROWD_VOL_100 19                                  /* (the choice for 100%) */
static int crowd_vol_of(int idx) { int v = ob_game_get(&host, idx); return 5 * ((v < 0 ? 0 : v >= CROWD_VOLS ? CROWD_VOLS - 1 : v) + 1); }
static void crowd_apply(void)
{
    segacd_set_crowd((ob_game_get(&host, CD_CROWD) ? 1 : 0) | (ob_game_get(&host, CD_CROWD_CD) ? 2 : 0));
    segacd_set_crowd_vol(crowd_vol_of(CD_CROWD_CARTVOL), crowd_vol_of(CD_CROWD_CDVOL));
    segacd_set_organ(ob_game_get(&host, CD_ORGAN));                    /* (the rink organ: its own row, Abdul 2026-11-30) */
}
#define EXT_ROWS_MAX 64                                   /* (an extension's rows after this game's own: native/ext.h) */
static ob_game_opt cd_opts[CD_OPTS + EXT_ROWS_MAX];
/* the Game rows that are the ROM's mods (game_page_init's row_mods[]) and the Cartridge preset's values, for frontend_mod_on */
struct row_mod { const char *key, *mod; };
static const struct row_mod *rm_tab;
static int rm_n;
static const signed char *rm_cart;
/* a row greyed out (Overbar's ob_game_set_dimmed): an extension's say, by the row's key */
static const char *row_dimmed(int index)
{
    if (((index >= CD_DF_CUSTOM0 && index < CD_DF_RATE0 + 22) || index == CD_DIFFICULTY + 4) && ob_game_get(&host, CD_DIFFICULTY) != 11)   /* (the difficulty ladder's Custom rows) */
        return "Counts only while Difficulty is Custom.";
    if (index == CD_DF_AUTO && ob_game_get(&host, CD_DIFFICULTY) == 11) return "Custom takes no Auto level.";
    return index >= 0 && index < CD_OPTS + EXT_ROWS_MAX && cd_opts[index].key ? ext_row_dimmed(cd_opts[index].key) : NULL;
}
static ext_row *ext_r;                                    /* (the extension's rows, cd_opts[CD_OPTS + k]) */
static int ext_n;
static int page_setting_up;                               /* (1 while ob_game_set_ops tells cd_changed each row's first value) */
static ext_more *more_r;                                  /* (the game's own rows an extension gives more choices: native/ext.h) */
static int more_n, more_idx[16];
static void more_changed(int index, int value)
{
    for (int k = 0; k < more_n; k++) if (more_idx[k] == index) ext_more_changed(k, value, page_setting_up);
}
/* the Widescreen rows (the Game page's, Overbar's Scaling page's) are one setting: the Scaling page's change shown on the Game page */
static void wide_rows_sync(void)
{
    static int seen = -1;
    if (!host.game_ready || host.widescreen == seen) return;
    if (seen >= 0 && ob_game_get(&host, CD_WIDESCREEN) != host.widescreen) ob_game_set(&host, CD_WIDESCREEN, host.widescreen);
    seen = host.widescreen;
    static int movie_seen = -1;                           /* (Movie scaling: the Game page's row and Scaling (Movie)'s are one setting too) */
    if (host.movie_own == movie_seen) return;
    if (movie_seen >= 0 && ob_game_get(&host, CD_MOVIELOOK) != host.movie_own) ob_game_set(&host, CD_MOVIELOOK, host.movie_own);
    movie_seen = host.movie_own;
}
static SDL_atomic_t cd_dedither;                          /* the movie's de-dither (Overbar's ob_postfx_mode) */
static SDL_atomic_t cd_smooth, cd_colour, cd_split;
/* debug: FIGHT typed on the keyboard arms the next check to start a fight (native_fight_cheat_take, mods/fight/fight.c's checkfight).
 * Offline only: a host-side flag is not pad input, so it stays off in a session or online play */
static SDL_atomic_t fight_cheat_on, fight_cheat_armed;
int native_fight_cheat_take(void)
{
    if (F.session || native_net_on()) return 0;
    return SDL_AtomicCAS(&fight_cheat_armed, 1, 0);
}
static int debug_offline(void) { return !F.session && !native_net_on(); }
/* the codes typed (debugcodes.c's, and FIGHT): each matched as the last letters typed */
static void fight_cheat_key(const SDL_Event *e)
{
    static char typed[9];
    static const struct { const char *code; int dc; } codes[] = { { "fight", -1 }, { "homegoal", DC_HOMEGOAL }, { "awaygoal", DC_AWAYGOAL },
        { "pshot", DC_PSHOT }, { "penalty", DC_PENALTY }, { "injury", DC_INJURY } };
    if (e->type != SDL_KEYDOWN || e->key.repeat || !SDL_AtomicGet(&fight_cheat_on) || !debug_offline()) return;
    SDL_Keycode k = e->key.keysym.sym;
    if (k < SDLK_a || k > SDLK_z) { typed[0] = 0; return; }
    size_t n = strlen(typed);
    if (n == 8) { memmove(typed, typed + 1, 7); n = 7; }
    typed[n] = (char)k; typed[n + 1] = 0; n++;
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        size_t c = strlen(codes[i].code);
        if (n < c || strcmp(typed + n - c, codes[i].code)) continue;
        if (codes[i].dc < 0) SDL_AtomicSet(&fight_cheat_armed, 1); else debugcodes_arm(codes[i].dc);
        fprintf(stderr, "debug: %s typed\n", codes[i].code);
        typed[0] = 0;
        return;
    }
}
static int cd_restart;                                    /* (the roster set changed: the console powers on again) */

/* the option of the rules page with this key, or -1 */
static int option_index(const char *key)
{
    for (int i = 0; i < F.o->noptions; i++) if (F.o->options[i].key && !strcmp(F.o->options[i].key, key)) return i;
    return -1;
}

/* the setup menu's Rosters line (src/optsetup.c setup_rosters_*): there while the Game page's "Rosters in the game's menu" is
 * on, never online. A change there is the Game page's Rosters row's: the console powers on again with them, straight to the
 * setup screen (setup_fast). The game's thread asks (roster_menu_req, the choice + 1); the window's acts. */
static int rosters_menu_on;
static SDL_atomic_t roster_menu_req;
static void rosters_menu_set(int on) { rosters_menu_on = on != 0; }
static int rosters_count(void)                           /* the roster sets to choose: the built-in ones, then the folders in rosters/ */
{
    int i = option_index("rules.rosters");
    return i >= 0 && F.o->options[i].count > 1 + ROSTERS_BUILTINS ? F.o->options[i].count : 1 + ROSTERS_BUILTINS;
}
static int rosters_now(void)
{
    int i = option_index("rules.rosters"), v = i >= 0 && F.opt_values ? F.opt_values[i] : 0;
    return v >= 0 && v < rosters_count() ? v : 0;
}
static const char *rosters_menu_word(void)
{
    static const char *const word[1 + ROSTERS_BUILTINS] = { "92-93 Cart", "92-93 Sega CD", "93-94 Opening", "93-94 Deadline" };
    int v = rosters_now(), i = option_index("rules.rosters");
    return v <= ROSTERS_BUILTINS || i < 0 ? word[v <= ROSTERS_BUILTINS ? v : 0] : F.o->options[i].names[v];   /* (a folder: its name) */
}
static void rosters_menu_change(int d2)
{
    int v = rosters_now() + d2, n = rosters_count();
    if (v < 0) v = n - 1;
    if (v >= n) v = 0;
    SDL_AtomicSet(&roster_menu_req, v + 1);
}

/* (native_rosters_play) the window's console powered on again with Rosters list entry i, as the Rosters line does it: 0, -1 no window
 * console, or a session */
/* the ROM mod named on in this game: a Game row that stands for it is not at its Cartridge preset value (the Title page's
 * Sega CD screens only for its Sega CD title, not the Deluxe Edition). 0 before the Game page is made (headless) */
int frontend_mod_on(const char *mod)
{
    if (!rm_tab || !rm_cart) return 0;
    for (int q = 0; q < rm_n; q++) {
        if (strcmp(rm_tab[q].mod, mod)) continue;
        for (int k = 0; k < CD_OPTS + EXT_ROWS_MAX; k++) {
            if (!cd_opts[k].key || strcmp(cd_opts[k].key, rm_tab[q].key)) continue;
            int v = ob_game_get(&host, k);
            if (!strcmp(rm_tab[q].key, "cd_title") && strcmp(mod, "deluxetitle") ? v == 1 : v != rm_cart[k]) return 1;
        }
    }
    return 0;
}

int frontend_rosters_play(int i)
{
    if (!F.m || F.session || native_net_on() || i < 0 || i >= rosters_count()) return -1;
    SDL_AtomicSet(&roster_menu_req, i + 1);
    return 0;
}

static void rule_from_row(const char *bare, int rule, int value);
/* ---- the NOSE4Web fixes (src/rules.h FIX_x, NHL94Genesis docs/NOSE4WEB.md): the NHL 94 Genesis ROM's nose4web mods, written here
 * from their descriptions (our own code). Found by the NHL94 Match Viewer project, brought to NHL 94 ROMs by NOSE4Web (Tickenest).
 * One row (Off, Recommended, All, Custom); Custom shows a row for each fix. The rows make the rule bytes RULE_FIXES_1-3. ---- */
static const struct { const char *key, *label; int recommended; const char *help; } fix_rows[FIX_COUNT] = {
    [FIX_COMEBACK] = { "fix_comeback", "Comeback bonus", 1, "The trailing team's third period bonus only in the second half of the period, as meant (the cartridge's compare is the wrong way round, so it came in the first half)." },
    [FIX_AGGRESSION] = { "fix_aggression", "Aggression rating", 1, "A player's aggression rises with his rating (the cartridge's wraps round at 16, so the most aggressive players played as the least)." },
    [FIX_POWERPLAY] = { "fix_power_play", "Power play ratings", 1, "The cartridge's teams play with the power play and penalty kill ratings EA gave them (the game read the two the wrong way round). A roster set keeps its own." },
    [FIX_BCHECK] = { "fix_sweep_check", "Sweep checks, penalties off", 1, "With penalties off, a player's sweep check knocks down as it does with penalties on (no extra roll against him)." },
    [FIX_PSTABLE] = { "fix_penalty_shot_table", "Penalty shot calls", 1, "A foul on a breakaway gives its own penalty shot (the cartridge's table was one entry out, so the shot named the wrong foul)." },
    [FIX_AWARENESS] = { "fix_awareness", "Forwards' awareness", 1, "Computer wingers and centres on offence time their decisions by their Offensive Awareness, as every other offence job does (not Defensive)." },
    [FIX_RUNAWAY] = { "fix_runaway", "Runaway speed", 0, "A skater no longer shoots off at up to twice top speed after taking over a pass receiver, getting up from a fall or missing a one-timer. Not recommended: a fun bug." },
    [FIX_PENALTYSHOT] = { "fix_penalty_shot", "Penalty shot retakes", 1, "A penalty shot stopped by another whistle is not taken again, and the puck can't float through the net and the boards (the ghost puck)." },
    [FIX_REPEATCHECK] = { "fix_repeat_check", "Repeated checks", 1, "A player can knock down the same opponent again once he is back up (the cartridge ignored that pair until some other check landed)." },
    [FIX_BENCHHOP] = { "fix_line_change_freeze", "Line change freeze", 1, "A penalty called while a player hops the boards no longer freezes the game." },
    [FIX_ASSIST2] = { "fix_give_and_go", "Give and go assist", 1, "A give and go keeps the second assist (the cartridge dropped it)." },
    [FIX_REGAINASSIST] = { "fix_regain_assist", "Puck won back assist", 1, "A player who wins the puck back and passes to the scorer gets his assist." },
    [FIX_ONETIMERASSIST] = { "fix_one_timer_assist", "One-timer assists", 1, "A one-timer goal keeps its assists when the shooter's stick touched the pass first." },
    [FIX_STICKSHOTS] = { "fix_stick_saves", "Stick saves count", 1, "A shot the goalie's stick knocks away counts as a shot on goal. Statistics only." },
    [FIX_SHORTHANDED] = { "fix_short_handed", "Three skaters at least", 1, "A team always keeps at least three skaters, however many of its players go to the box." },
    [FIX_ROCKETPASS] = { "fix_rocket_pass", "Rocket pass", 1, "Passes travel at their proper speed: the time to the receiver is worked out in 1/64 s, not in whole eighths cut down (which sent some passes at nearly twice their speed)." },
    [FIX_ORGAN] = { "fix_organ_after_pause", "Organ after a pause", 1, "The organ carries on with its song after a pause, from where it was." },
    [FIX_FODOTS] = { "faceoff_dots", "Faceoffs on the dots", 0, "Every faceoff on one of the nine dots, as today: centre ice after a goal, the penalised team's end after a penalty, else the nearest dot. A league rule. League's: as the roster set's format.ini says (faceoff_dots; the cartridge's rosters: off); Off or On whatever the set says." },
    [FIX_HYBRIDICING] = { "icing", "Icing", 0, "Touch: the cartridge's icing, called when a defender touches the puck. Hybrid: decided as the puck crosses the goal line, by who is nearer the end zone dot. A league rule. League's: as the roster set's format.ini says (icing; the cartridge's rosters: touch)." },
    [FIX_INSTIGATOR] = { "fix_instigator", "Instigator serves his minor", 0, "With Fighting on: the instigator's minor goes to the player who started the fight, not to a teammate." },
    [FIX_GREENFAN] = { "fix_greenfan", "The fan in green", 1, "On the penalty screen's side-on rink: the crowd fan beside the stairs gets his own arm and leg tiles back (the cartridge's map used pieces of other fans)." },
    [FIX_NOICING] = { "fix_no_icing", "No icing", 0, "Icing is never called." },
    [FIX_OFFLINESC1] = { "fix_off_plays_sc1", "Line changes Off: Sc1", 0, "With line changes Off (or Auto), the teams play their Sc1 line all game, not the NLC (no line change) line." },
    [FIX_SNIPING] = { "fix_sniping", "Pulled-goalie sniping", 0, "With a team's own goalie off the ice (a delayed penalty or a late pull), its shots from close in were always dead on target. They now take the usual accuracy roll. Some leagues like the sniping, so it is off in Recommended." },
    [FIX_SHOTSCATTER] = { "fix_shot_scatter", "Bottom net shot aim", 0, "Shots at the bottom net miss as often as shots at the top net (the cartridge halved their up-and-down scatter)." },
    [FIX_CENTREDEF] = { "fix_centre_defence", "Computer centre's defence", 0, "Outside its zone a computer centre on defence covers between the puck and its own net at both ends (the cartridge had it mirrored for the team shooting at the bottom net)." },
    [FIX_GOALIETURN] = { "fix_goalie_turn", "Goalie turning", 0, "A computer goalie never turns round through his own net (the cartridge checked only the top goalie's side)." },
    [FIX_GOALIEBLADE] = { "fix_goalie_blade", "Bottom goalie's stick", 0, "The bottom goalie's stick blade sits where the top goalie's does, mirrored (in the cartridge it sat nearer his body)." },
    [FIX_BLINDRING] = { "fix_blind_ring", "Five-hole blind spot", 0, "A loose puck 8 to 14 from a goalie's blade touched nothing (too near for his body test, too far for his stick). His body now stops it." },
    [FIX_CROWD] = { "fix_crowd_bonus", "Crowd bonus", 0, "The crowd's +2 Agility and Speed come only while the crowd meter is past its record (the cartridge gave them all game). With Sega CD skating, its doubled boost follows the meter too." },
};
_Static_assert(FIX_COUNT == 30, "the Game page's layout lists 30 fix rows");
_Static_assert(FIX_COUNT <= 32, "four rule bytes of fix bits (RULE_FIXES_1-4)");
static const char *const nose_names[4] = { "off", "recommended", "all", "custom" };
/* the fix rows' values into the rule bytes (settings.ini rules.fixes_1-3, and this game's rules from now on) */
static int league_row(int f) { return f == FIX_FODOTS || f == FIX_HYBRIDICING; }   /* (league's / off / on: not a bit) */
/* the other rows that come with the roster (the ROM's "Comes with the roster": format.ini [rules] rink, arenas, lines, mods/
 * leaguefmt.c): each row's first choice is League's, the roster set's format.ini (the cartridge's where it says nothing); the
 * others are the rule's or the picture's own, one place on */
static const char *const arena_pick[3] = { "league's", "off", "on" }, *const lines_pick[3] = { "league's", "3 lines", "4 lines" },
                  *const rink_pick[5] = { "league's", "cartridge", "solid", "today's", "today's dotted" };
static void roster_rows(const char *dir)
{
    int rink, arenas, lines;
    league_rules_more(dir, &rink, &arenas, &lines);
    int v = ob_game_get(&host, CD_ARENAS);
    rule_from_row("arena_rinks", RULE_ARENAS, v ? v - 1 : arenas > 0);
    v = ob_game_get(&host, CD_LINES);
    rule_from_row("lines", RULE_LINES, v ? v - 1 : lines > 0);
    v = ob_game_get(&host, CD_RINKLINES);
    rinklines_set(v ? v - 1 : rink > 0 ? rink : 0);
    rule_from_row("league_ot", RULE_LEAGUE_OT, league_rules_ot(dir));   /* (no row: the set's overtime_skaters, src/penalty.c n4w_ot_fewer) */
}
static void fixes_from_rows(void)
{
    uint8_t b[4] = { 0, 0, 0, 0 };
    int dots, hybrid;                                     /* (the league rules: "league's" plays the next game's roster set's format.ini) */
    char dir[600] = "";
    int ri = F.opt_values ? option_index("rules.rosters") : -1;   /* (the Rosters row's set: the next game's) */
    if (ri >= 0) rosters_list_dir(F.opt_values[ri], dir, sizeof dir);
    league_rules(ri >= 0 ? dir : rosters_next_dir(), &dots, &hybrid);
    roster_rows(ri >= 0 ? dir : rosters_next_dir());
    for (int f = 0; f < FIX_COUNT; f++) {
        int v = ob_game_get(&host, CD_FIX0 + f);
        if (league_row(f)) v = v == 2 || (v == 0 && (f == FIX_FODOTS ? dots : hybrid));
        if (v) b[f / 8] |= (uint8_t)(1 << (f % 8));
    }
    if (!F.opt_values) return;
    int changed = 0;
    for (int k = 0; k < 4; k++) {
        char key[32], v[8];
        snprintf(key, sizeof key, "rules.fixes_%d", k + 1);
        int i = option_index(key);
        if (i < 0 || F.opt_values[i] == b[k]) continue;
        F.opt_values[i] = b[k];
        snprintf(v, sizeof v, "%d", b[k]);
        mdrt_settings_set(F.set, key, v);
        changed = 1;
        if (!F.session) rules[RULE_FIXES_1 + k] = b[k];
    }
    if (!changed) return;
    settings_write();
    if (!F.session && F.o->options_use) F.o->options_use(F.opt_values, F.user);
}
/* the NOSE4Web row: Off, Recommended or All sets the fix rows; Custom leaves them as they are */
static void nose_row(int value)
{
    for (int f = 0; f < FIX_COUNT; f++) {
        if (value < 3) {
            int v = league_row(f) ? (value == 2 ? 2 : 0) : value == 2 || (value == 1 && fix_rows[f].recommended);
            if (ob_game_get(&host, CD_FIX0 + f) != v) ob_game_set(&host, CD_FIX0 + f, v);
        }
    }
    fixes_from_rows();
}
static void cd_changed(void *ctx, int index, int value)
{
    (void)ctx;
    if (index == CD_NOSE) { nose_row(value); return; }
    if (index >= CD_FIX0 && index < CD_FIX0 + FIX_COUNT) {   /* (a fix row by hand: the NOSE4Web row says what the rows now are) */
        int off = 1, all = 1, rec = 1;
        for (int f = 0; f < FIX_COUNT; f++) {
            int v = ob_game_get(&host, CD_FIX0 + f);
            if (league_row(f)) { off &= v == 0; rec &= v == 0; all &= v == 2; continue; }   /* (the league's: as Off and Recommended leave it) */
            off &= !v; all &= v; rec &= v == fix_rows[f].recommended;
        }
        int n = off ? 0 : rec ? 1 : all ? 2 : 3;
        if (ob_game_get(&host, CD_NOSE) != n) ob_game_set(&host, CD_NOSE, n);
        fixes_from_rows();
        return;
    }
    if (index == CD_MUSIC) { segacd_set_music(value); return; }
    if (index == CD_CROWD || index == CD_CROWD_CARTVOL || index == CD_CROWD_CD || index == CD_CROWD_CDVOL || index == CD_ORGAN) { crowd_apply(); more_changed(index, value); return; }
    if (index == CD_VOICE) { segacd_set_voice(value); return; }
    if (index == CD_SCREENS) { segacd_set_screens(value); return; }
    if (index == CD_TITLE) {                              /* (the cartridge's, the disc's or the Deluxe Edition's; an extension's after) */
        int ext = 0;
        for (int k = 0; k < more_n; k++) ext |= more_idx[k] == CD_TITLE;
        segacd_set_title(value == 1 ? 1 : 0);
        deluxetitle_set(!ext && value == 2);              /* (an extension's own choices in place of ours: its 2 is its own) */
        if (ext) segacd_set_title(value);
        more_changed(index, value);
        return;
    }
    if (index == CD_INTRO) { segacd_set_intro(value == 1); more_changed(index, value); return; }
    if (index == CD_DEDITHER) { SDL_AtomicSet(&cd_dedither, value); return; }
    if (index == CD_SMOOTH) { SDL_AtomicSet(&cd_smooth, value); return; }
    if (index == CD_COLOUR) { SDL_AtomicSet(&cd_colour, value); return; }
    if (index == CD_SPLIT) { SDL_AtomicSet(&cd_split, value); return; }
    if (index == CD_MOVIELOOK) { host.movie_own = value != 0; return; }   /* (hook_frame keeps the two rows alike) */
    if (index == CD_PHOTOS) { segacd_set_photos(value); return; }
    if (index == CD_CAREER) { segacd_set_career(value, ending); return; }
    if (index == CD_PCPHOTOS) { cardcolor_set(value); return; }
    if (index == CD_BOX) { ob_box_set_show(value); return; }   /* (the next start's; Overbar's own row goes) */
    if (index == CD_SFX) { segacd_set_sfx(value == 1); more_changed(index, value); return; }   /* (the cartridge's or the Sega CD disc's; an extension's after) */
    if (index == CD_SFXALL) { sfxall_set(value); return; }
    if (index == CD_WHITEICE) { whiteice_set(value); return; }
    if (index == CD_BENCHFLOOR) { benchfloor_set(value); return; }
    if (index == CD_RINKLINES) { fixes_from_rows(); return; }   /* (League's: the roster set's format.ini, roster_rows) */
    if (index == CD_BTNICONS) { btnicons_set(value); return; }
    if (index == CD_SKINTONES) { skintone_set(value); return; }
    if (index == CD_FOFACES) { pcs_fo_face_set(value); return; }
    if (index == CD_SMOOTHFADE) { pclayers_smooth_set(value); return; }
    if (index == CD_SB92COLOUR) { score92_full_set(value); return; }
    if (index == CD_FIGHTCHEAT) { SDL_AtomicSet(&fight_cheat_on, value); return; }
    if (index == CD_DEBUGPER) { debugcodes_period(value); return; }
    if (index == CD_WIDESCREEN) { host.widescreen = value != 0; return; }   /* (hook_frame keeps the two rows alike) */
    if (index == CD_ROSTERMENU) { rosters_menu_set(value); return; }
    if (index == CD_ROSTERS && F.opt_values) {             /* a roster set plays from a power on: the console's, now */
        int i = option_index("rules.rosters");
        if (i < 0) return;
        int now = F.opt_values[i], v = value >= 0 && value < rosters_count() ? value : 0;
        if (v == now) return;
        F.opt_values[i] = v;
        mdrt_settings_set(F.set, "rules.rosters", F.o->options[i].names[v]);
        settings_write();
        if (F.session) return;
        if (F.o->options_use) F.o->options_use(F.opt_values, F.user);
        fixes_from_rows();                                /* (the league rules follow the new set's format.ini) */
        cd_restart = F.thread != NULL;
        return;
    }
    if (index == CD_ICECREST) {                           /* (the roster set is built with it: a power on, as a new roster set) */
        int was = rules[RULE_ICECREST];
        rule_from_row(cd_rows[index].key, cd_rows[index].rule, value);
        if (!F.session && was != rules[RULE_ICECREST] && !rosters_next_is_cartridge()) cd_restart = F.thread != NULL;
        return;
    }
    if (index >= CD_OPTS && index < CD_OPTS + ext_n) {   /* (an extension's row: its rule set as the page's own, then the extension told) */
        const ext_row *r = &ext_r[index - CD_OPTS];
        if (r->rule >= 0 && r->rule < RULE_COUNT) rule_from_row(r->key, r->rule, value);
        ext_row_changed(index - CD_OPTS, value, page_setting_up);
        return;
    }
    if (index < 0 || index >= CD_ROWS) return;
    if (index == CD_ARENAS || index == CD_LINES) { fixes_from_rows(); return; }   /* (League's or one of the rule's: roster_rows) */
    rule_from_row(cd_rows[index].key, cd_rows[index].rule, value);
}

/* an extension's row (native/ext.h): its choice, and a change to it as the player's (the page shows it, its rule set) */
int ext_row_get(int row) { return row >= 0 && row < ext_n && host.game_ready ? ob_game_get(&host, CD_OPTS + row) : 0; }
void ext_row_set(int row, int value)
{
    if (row < 0 || row >= ext_n || !host.game_ready) return;
    ob_game_set(&host, CD_OPTS + row, value);
    if (ext_r[row].rule >= 0 && ext_r[row].rule < RULE_COUNT) rule_from_row(ext_r[row].key, ext_r[row].rule, value);
}

/* a row of the game's own (native/ext.h): by its key, set as the player would */
int ext_game_row_set(const char *key, int value)
{
    if (!host.game_ready || !key) return 0;
    for (int k = 0; k < CD_OPTS; k++)
        if (cd_opts[k].key && !strcmp(cd_opts[k].key, key)) {
            if (value < 0 || value >= cd_opts[k].nchoices) return 0;
            ob_game_set(&host, k, value);
            cd_changed(NULL, k, value);
            return 1;
        }
    return 0;
}
/* a rule's choice in settings.ini (the next game's), and the rule set as a row of the page sets it (native/ext.h) */
int ext_rule_setting(const char *key)
{
    char k[64];
    if (!F.opt_values || !key) return -1;
    snprintf(k, sizeof k, "rules.%s", key);
    int i = option_index(k);
    return i < 0 ? -1 : F.opt_values[i];
}
void ext_rule_set(const char *key, int rule, int value) { if (rule >= 0 && rule < RULE_COUNT) rule_from_row(key, rule, value); }

/* a Game page row's rule (rules.<key>) set to value: kept in settings.ini, the next power on's and this game's from now on */
static void rule_from_row(const char *bare, int rule, int value)
{
    char key[64];
    if (!F.opt_values) return;
    snprintf(key, sizeof key, "rules.%s", bare);
    int i = option_index(key);
    if (i < 0) return;
    if (F.opt_values[i] == value) return;
    F.opt_values[i] = value;
    mdrt_settings_set(F.set, key, F.o->options[i].names[value]);
    settings_write();
    if (F.session) return;                              /* (a session plays by the host's rules) */
    if (F.o->options_use) F.o->options_use(F.opt_values, F.user);   /* (the next power on's) */
    rules[rule] = (uint8_t)value;                         /* (and this game's, from now on) */
}

/* the disc's intro movie (segacd_intro_hook, the game's thread): the window's loop plays it, this waits */
static SDL_atomic_t intro_state;                         /* 1 asked for, 2 playing, 0 none */
static void intro_hook(void)
{
    if (F.session || (!segacd_disc() && !ext_intro_on())) return;   /* (a session's machines keep step: no movie; an extension's own needs no disc) */
    SDL_AtomicSet(&intro_state, 1);
    while (SDL_AtomicGet(&intro_state) && !ending()) SDL_Delay(5);
}

static void intro_tick(void)
{
    int st = SDL_AtomicGet(&intro_state);
    char intro_base[1100];                               /* (the made files: segacd-intro.dedither, .smooth, .colour) */
    snprintf(intro_base, sizeof intro_base, "%s", beside("segacd-intro"));
    {   /* the movie's made passes, made from the start (once the disc is found and the options are read), so it need not wait */
        static int prepared;
        if (!prepared && segacd_searched() && host.game_ready) {
            prepared = 1;
            if (segacd_disc() && !F.session && ob_game_get(&host, CD_INTRO) == 1)
                segacd_movie_prepare(segacd_disc(), "HOCKEY.SEG", SDL_AtomicGet(&cd_dedither), SDL_AtomicGet(&cd_smooth), SDL_AtomicGet(&cd_colour),
                                     SDL_AtomicGet(&cd_split), intro_base, beside("rife-v4.6"));
        }
    }
    static int ext_movie;                                /* (the extension's own movie in the disc's place: ext_intro_on) */
    if (st == 1) {
        ext_movie = ext_intro_on() != 0;
        SDL_AtomicSet(&intro_state, (ext_movie ? ext_intro_start(F.dev, F.rate)
                                               : segacd_movie_start(segacd_disc(), "HOCKEY.SEG", F.dev, F.rate, SDL_AtomicGet(&cd_dedither),
                                                                    SDL_AtomicGet(&cd_smooth), SDL_AtomicGet(&cd_colour), SDL_AtomicGet(&cd_split), intro_base,
                                                                    beside("rife-v4.6"))) ? 2 : 0);
    } else if (st == 2 && !(ext_movie ? ext_intro_tick() : segacd_movie_tick())) SDL_AtomicSet(&intro_state, 0);
    if (st && !SDL_AtomicGet(&intro_state)) {           /* (over or skipped: black until the game's next frame, not the screen before the movie;
                                                          * an extension's movie: its colour) */
        uint32_t c = ext_movie ? ext_intro_end_colour() : 0xFF000000u;
        SDL_LockMutex(F.lock);
        for (int i = 0; i < WIDE_MAX_W * 240; i++) F.picture[i] = c;
        SDL_AtomicSet(&after_movie, 1);
        SDL_AtomicSet(&F.fresh, 1);
        SDL_UnlockMutex(F.lock);
    }
}

/* the Sound effects row says when the Sega CD disc was not found (its choice does nothing then; an extension's label in its place) */
static void sfx_label(void)
{
    static char lb[96];
    int cd = segacd_searched() && !segacd_disc();
    snprintf(lb, sizeof lb, "Sound effects%s", cd ? " (no Sega CD disc)" : "");
    cd_opts[CD_SFX].label = lb;
}

/* the disc's rows say so when no disc was found beside the program (they do nothing then) */
static void cd_no_disc(void)
{
    static int done;
    if (done || !segacd_searched()) return;
    done = 1;
    sfx_label();
    if (segacd_disc()) return;
    static char labels[CD_OPTS][64];
    for (int k = CD_MUSIC; k <= CD_CAREER; k++) {
        if (!cd_opts[k].label || k == CD_SFX) continue;   /* (the Sound effects row's own: sfx_label) */
        snprintf(labels[k], sizeof labels[k], "%s (no disc found)", cd_opts[k].label);
        cd_opts[k].label = labels[k];
    }
}

/* the colour photos' row says so when neither PC game's portraits were found */
static void pc_no_files(void)
{
    static int done;
    if (done || !cardcolor_searched()) return;
    done = 1;
    if (!cardcolor_found()) cd_opts[CD_PCPHOTOS].label = "Colour player photos (no NHL 95 or 94 PC files found)";
}

/* the Season mode row says so when the power on found no NHL 95 Genesis image (native/rules.c: the rule stays off) */
extern volatile int rules_season_no_rom;
static void season_no_rom(void)
{
    static int done;
    if (done || !rules_season_no_rom) return;
    done = 1;
    cd_opts[CD_SEASON].label = "Season mode (needs an NHL 95 Genesis ROM beside the program)";
}
/* The Game page's pictures (ob_game_set_preview): a row that is one of the ROM's mods shows that mod's before and after,
 * previews/MOD/native/{before,after}.png beside the program (NHL94Genesis's npm run mods:preview makes them from your own
 * ROM: output/previews/; the ROM's pictures, previews/MOD/rom/, where there are no native ones). Loaded once a mod. */
static const char *row_pic_mod[CD_OPTS + EXT_ROWS_MAX][2];   /* (a row's mods, from row_mods: rink_lines has two) */
static struct pic_cache { const char *mod; int ok; mdrt_png b, a; } pic_cache[24];
static int load_pic(const char *mod, const char *side, const char *which, mdrt_png *out)
{
    char rel[200], why[120];
    size_t n;
    snprintf(rel, sizeof rel, "previews/%s/%s/%s.png", mod, side, which);
    uint8_t *b = read_file(beside(rel), &n);
    int r = b && mdrt_png_read(b, n, out, why, sizeof why) == 0;
    free(b);
    return r;
}
static int row_preview(int index, ob_game_pic *before, ob_game_pic *after)
{
    if (index < 0 || index >= CD_OPTS + EXT_ROWS_MAX || !row_pic_mod[index][0]) return 0;
    const char *mod = row_pic_mod[index][0];
    if (row_pic_mod[index][1] && !strcmp(cd_opts[index].key, "rink_lines") && ob_game_get(&host, index) == 2) mod = row_pic_mod[index][1];   /* (solid: its own) */
    struct pic_cache *c = NULL;
    for (int k = 0; k < (int)(sizeof pic_cache / sizeof *pic_cache) && !c; k++)
        if (!pic_cache[k].mod || !strcmp(pic_cache[k].mod, mod)) c = &pic_cache[k];
    if (!c) return 0;
    if (!c->mod) {
        c->mod = mod;
        c->ok = (load_pic(mod, "native", "before", &c->b) && load_pic(mod, "native", "after", &c->a))
             || (mdrt_png_free(&c->b), mdrt_png_free(&c->a), memset(&c->b, 0, sizeof c->b), memset(&c->a, 0, sizeof c->a),
                 load_pic(mod, "rom", "before", &c->b) && load_pic(mod, "rom", "after", &c->a));
    }
    if (!c->ok) return 0;
    *before = (ob_game_pic){ c->b.rgba, c->b.width, c->b.height, c->b.width };
    *after = (ob_game_pic){ c->a.rgba, c->a.width, c->a.height, c->a.width };
    return 1;
}


static void game_page_init(void)
{
    static const char *const labels[CD_ROWS] = { "Sega CD skating", "Sega CD corner bounce", "Sega CD penalty shot box",
                                                  "Sega CD playoff password", "Sega CD shot data fix", "Sega CD uniforms",
                                                  "Sega CD sound choices", "Sega CD song timing", "Sega CD period end", "Fighting", "Fight ratings", 
                                                  "Fake shot", "Drop pass",
                                                  "Ticker highlights", "Weight bug fix", "Extra buttons", "Season mode", "Shot blocking",
                                                  "Arena rinks", "Lines", "CPU opponent", "Score box", "PC player sprites",
                                                  "Goalie hold before the whistle", "Goalie hold after a dive catch", "Pad goalie: to each side",
                                                  "Pad goalie: out of the net", "Pad goalie: carry the puck to", "Tiring on the ice",
                                                  "Rest on the bench", "Speed burst costs", "Speed burst gives", "Stopping and turning",
                                                  "A penalty minute", "Line change box", "Hot and cold swing",
                                                  "Hold B to take the goalie", "Unlimited stamina", "Skating costs energy", "Puck friction",
                                                  "Base weight", "Referees", "Calls on a delayed penalty", "Shootout shooters from Sc1",
                                                  "A knockdown costs", "A hold or hook costs", "Injuries",
                                                  "Computer's most rested line", "Clutch time", "Choppy ice", "Real-time clock",
                                                  "Instigator minor", "Fights a game", "Fight loser hurt", "Fighters sit", "Fights 4 on 4",
                                                  "Fight momentum", "Injury penalty names", "Injured sit out the shootout",
                                                  "Overtime skaters", "Regular season overtime",
                                                  "Difficulty", "Catch-up", "Auto level", "Referee leans", "Custom scaling", "CPU offence", "CPU defence", "CPU goalie", "CPU speed", "Your offence", "Your defence", "Your goalie", "Your speed", "CPU shoots more", "CPU hits more", "CPU reacts quicker", "CPU rides its stars", "CPU agility", "CPU speed", "CPU offensive awareness", "CPU defensive awareness", "CPU shot power", "CPU checking", "CPU stickhandling", "CPU shot accuracy", "CPU endurance", "CPU shoot / pass", "CPU passing", "Your agility", "Your speed", "Your offensive awareness", "Your defensive awareness", "Your shot power", "Your checking", "Your stickhandling", "Your shot accuracy", "Your endurance", "Your shoot / pass", "Your passing", 
                                                  "Black until the face-off is drawn", "Matchup pictures without colour flashes", "Long names fit the penalty line", "Face-off close-up", "Coach and backup goalie",
                                                  "Centre ice crest" };
    for (int k = 0; k < CD_ROWS; k++) {
        char key[64];
        snprintf(key, sizeof key, "rules.%s", cd_rows[k].key);
        int i = option_index(key);
        cd_opts[k] = (ob_game_opt){ cd_rows[k].key, labels[k], i >= 0 ? F.o->options[i].names : cd_off_on, i >= 0 ? F.o->options[i].count : 2, i >= 0 && F.opt_values ? F.opt_values[i] : 0, 1, cd_rows[k].group };
    }
    int r = option_index("rules.rosters");
    static const char *const roster_sets[1 + ROSTERS_BUILTINS] = { "cartridge (1992-93 trade deadline)", "Sega CD (1992-93 after the expansion draft)",
                                                                    "1993-94 opening night", "1993-94 trade deadline" };
    int rv = r >= 0 && F.opt_values ? F.opt_values[r] : 0, rn = rosters_count();
    static const char *sets[64];                          /* (the built-in ones as above, then the folders in rosters/ by their labels) */
    if (rn > 64) rn = 64;
    for (int k = 0; k < rn; k++) sets[k] = k <= ROSTERS_BUILTINS ? roster_sets[k] : F.o->options[r].labels ? F.o->options[r].labels[k] : F.o->options[r].names[k];
    cd_opts[CD_ROSTERS] = (ob_game_opt){ "rosters", "Rosters (restarts)", sets, rn, rv >= 0 && rv < rn ? rv : 0, 1, 2 };
    cd_opts[CD_ROSTERMENU] = (ob_game_opt){ "rosters_menu", "Rosters in the game's menu", cd_off_on, 2, 0, 0, 2 };
    static const char *const music[2] = { "cartridge", "Sega CD" }, *const crowd[3] = { "cartridge", "Sega CD", "both" };
    cd_opts[CD_MUSIC] = (ob_game_opt){ "cd_music", "Music", music, 2, 0, 0, 3 };
    (void)crowd;
    static char vol_names[CROWD_VOLS][8];                /* (saved by name: an older ini's "25%" .. "200%" still reads) */
    static const char *vols[CROWD_VOLS];
    for (int k = 0; k < CROWD_VOLS; k++) { snprintf(vol_names[k], sizeof vol_names[k], "%d%%", 5 * (k + 1)); vols[k] = vol_names[k]; }
    cd_opts[CD_CROWD] = (ob_game_opt){ "crowd_cart", "Cartridge crowd bed", cd_off_on, 2, 1, 0, 3 };   /* (the cartridge's own noise, following the crowd meter) */
    cd_opts[CD_CROWD_CARTVOL] = (ob_game_opt){ "crowd_cart_vol", "Cartridge crowd volume", (const char *const *)vols, CROWD_VOLS, CROWD_VOL_100, 0, 3 };
    cd_opts[CD_CROWD_CD] = (ob_game_opt){ "crowd_cd", "Sega CD crowd bed", cd_off_on, 2, 0, 0, 3 };     /* (the disc's track 2) */
    cd_opts[CD_CROWD_CDVOL] = (ob_game_opt){ "crowd_cd_vol", "Sega CD crowd volume", (const char *const *)vols, CROWD_VOLS, CROWD_VOL_100, 0, 3 };
    static const char *const organ[3] = { "Genesis", "Sega CD", "Genesis, Hammond" };   /* (Genesis, Hammond: the ROM's organ mod, native/sfxall.c) */
    cd_opts[CD_ORGAN] = (ob_game_opt){ "rink_organ", "Rink organ", organ, 3, 1, 0, 4 };         /* (an extension may give more choices: ext_more_rows) */
    static const char *const voice[3] = { "off", "speech only", "speech and music" };   /* (speech only: Ron Barr alone as on the disc) */
    cd_opts[CD_VOICE] = (ob_game_opt){ "cd_voice", "Ron Barr scouting voice", voice, 3, 0, 0, 3 };
    cd_opts[CD_SCREENS] = (ob_game_opt){ "cd_screens", "Opening screens", music, 2, 0, 0, 3 };
    static const char *const title_from[3] = { "Cartridge", "Sega CD", "Deluxe Edition" };   /* (Deluxe Edition: the ROM's deluxetitle mod, mods/deluxetitle/host/deluxetitle.c) */
    cd_opts[CD_TITLE] = (ob_game_opt){ "cd_title", "Title page", title_from, 3, 0, 0, 3 };   /* (an extension may give its own choices: ext_more_rows) */
    cd_opts[CD_INTRO] = (ob_game_opt){ "cd_intro", "Intro movie", cd_intro_from, 2, 0, 0, 3 };   /* (an extension may give more choices: ext_more_rows) */
    cd_opts[CD_DEDITHER] = (ob_game_opt){ "cd_dedither", "Movie de-dither", ob_postfx_names, OB_POSTFX_MODES, 0, 0, 3 };
    static const char *const smooth[2] = { "original", "30 fps" }, *const colour[2] = { "original", "enhanced" };
    cd_opts[CD_SMOOTH] = (ob_game_opt){ "cd_smooth", "Movie frame rate", smooth, 2, 0, 0, 3 };
    cd_opts[CD_COLOUR] = (ob_game_opt){ "cd_colour", "Movie colour", colour, 2, 0, 0, 3 };
    static const char *const split[2] = { "off", "50/50 split" };
    cd_opts[CD_SPLIT] = (ob_game_opt){ "cd_movie_split", "Movie 50/50 demo", split, 2, 0, 0, 3 };   /* (left the disc's own, right de-dithered, coloured, 30 fps) */
    static const char *const movie_scaling[2] = { "same as the game", "its own" };
    host.has_movie = 1;                                   /* (the overlay lists Scaling (Movie): the intro movie's own look) */
    cd_opts[CD_MOVIELOOK] = (ob_game_opt){ "movie_scaling", "Movie scaling", movie_scaling, 2, host.movie_own ? 1 : 0, 0, 3 };   /* (its own: the overlay's Scaling (Movie) page) */
    cd_opts[CD_PHOTOS] = (ob_game_opt){ "cd_photos", "Player photos", music, 2, 0, 0, 3 };
    static const char *const career[2] = { "off", "B on a player card" };
    cd_opts[CD_CAREER] = (ob_game_opt){ "cd_career", "Career stats", career, 2, 0, 0, 3 };
    static const char *const sfx_from[2] = { "cartridge", "Sega CD" };
    cd_opts[CD_SFX] = (ob_game_opt){ "cd_sfx", "Sound effects", sfx_from, 2, 0, 0, 3 };   /* (an extension may give more choices: ext_more_rows) */
    static const char *const sfx_limit[2] = { "cartridge (limited)", "all sounds" };
    cd_opts[CD_SFXALL] = (ob_game_opt){ "sound_limit", "Sound limit", sfx_limit, 2, 0, 0, 3 };   /* (this machine's sound only) */
    {   static const char *const hp[] = {
            "The Sega CD's skating speed, a touch different from the cartridge.", "The puck's bounce off the corners, as on the Sega CD.",
            "The penalty shot box takes the pad, as on the Sega CD.", "The Sega CD's playoff password rules.",
            "The Sega CD's fix for the shot data.", "The Sega CD's uniform colours for each team.",
            "The Sega CD's sounds: the ding at line changes and breaks.", "Songs play when the Sega CD plays them: in the second half of a period.",
            "At a period's end the Sega CD goes straight to the song.",
            "NHL 93's fights: a hard check between two fighters can start one (B low punch, C high punch, A grab).",
            "Who fights, and how hard, when Fighting is on. Cartridge: the 94 cartridge's fighting values, which only a handful of players are high enough in to start a fight. NHLPA 93 + NHL 96: every skater's rating from your NHLPA 93 cartridge and NHL 96 PC disc, by name (in both: the two together), on NHL 93's scale; a player in neither gets one from his penalty minutes or the cartridge's value. Online, the host's files decide.",
            "NHL 95 Genesis's fake shot: let go of A with the puck in the attacking zone and he winds up a shot that does not go.",
            "NHL 95 Genesis's drop pass: press A with the pad pulled back.",
            "The other games on the score ticker. Cartridge: they have played 0 to 2 periods when your game starts, so the first highlight can come at the first intermission at the earliest. From the pregame: they may have played all 3, so a close one goes to overtime and its highlight plays at the Start Game screen.",
            "The cartridge's weight bug. Off: as on the cartridge, when you check someone the game adds up the two players' weights in a number that runs out at 255 and wraps round, so the heaviest players are the easiest to knock down. On: the weights are added up in full, so a heavy player is harder to knock down than a light one, as the ratings mean. NOSE4Web: a pad player's check counts from 120 as the computer's does (the cartridge doubles it for him), so the sum never wraps; the NHL 94 Genesis ROM's weight fix.",
            "Buttons beyond the Genesis pad's A, B, C and Start, each set in Input > Controllers (or settings.ini): Take the goalie (what holding B does with manual goalie), Manual / auto goalie (the pause menu's goalie item, for your pad), and Line A, B or C (a line change straight to that line of the line box, with line changes on). Off: the cartridge's pad, and those buttons do nothing.",
            "NHL 95's season mode, in the cartridge's look: Play Mode adds Game With Trades, New Season, Continue Season, Trade Players, Create Player, Sign Free Agents and Release Players. A season with standings, a calendar, league leaders, injuries, trades and the playoffs, kept in a save file of its own (your cartridge save stays as it is). Its pictures come from your NHL 95 Genesis ROM. Off: the cartridge's five play modes. Takes effect when the game starts.",
            "NHL 95's shot blocks. NHL 95 PC: A with no one in reach dives, slides or kneels in front of a shot, and defenders do it themselves. NHL 95 Genesis: A while a shooter winds up (or just after the shot) kneels to block, and defenders in the shot's line do it too.",
            "The old arenas' shorter rinks, as the NHL 94 Genesis ROM's arenas mod has them: when the home team plays in Boston Garden (191 ft: 8 ft out of the end zones), Buffalo's Memorial Auditorium (196 ft: 5 ft out of the neutral zone) or Chicago Stadium (188 ft: 11 ft out of the neutral zone), whole rows of the rink are left out and play skips over them; every other arena, and today's teams, keep the cartridge's rink. League's: as the roster set's format.ini says (arenas; off where it says nothing). A game rule: online, the host's." ,
            "How a team's lines go, with line changes on (Off: one line all game, as the cartridge). 3 lines: the cartridge's Sc1, Sc2 and Chk, each with its own defence pair. 4 lines: NHL 95 PC's four forward lines (Ln1 to Ln4) and three defence pairs; each forward line change puts the next pair on, so the pairs turn over on their own (the line box shows the next one, D1 to D3). The box's A, B and C are the three forward lines not just on. Line 4 is the roster set's fourth line (lines.csv F4), or the best three forwards left. The line editor edits Ln1 to Ln4 and the pairs D1 to D3 apart, then the power play and penalty kill units. The computer changes lines by NHL 95 PC's coach: four lines when the score is close, the top lines late when behind. League's: as the roster set's format.ini says (lines; 3 lines where it says nothing).",
            "How the computer plays, as the NHL 94 Genesis ROM's cpu mod has it. Original: the cartridge's computer. Sharp: it thinks twice as fast as the cartridge's, takes the good shots at once (the open side, a goalie down or moving across), gets in the shot's lane, never jumps a face off and pulls its goalie 1 or 2 down late. Human-like: it thinks at a human's pace (2 to 4 frames), steers every 3 frames, takes the good shots at once, never jumps a face off and aims it back to a defenceman, pulls its goalie 1 down late, leans its defence toward the side you shoot from most, and plays its puck carrier and goalie by the pad player's rule values. Skating, shots, hits, saves and ratings stay the cartridge's; a team with a pad on it keeps the cartridge's computer for its team-mates. A game rule: online, the host's.",
            "The score box in the corner, as the NHL 94 Genesis ROM's scorebox92 mod has it. Cartridge: each team's name and score. NHL 92: NHL 92's box, the cartridge's frame with each team's logo over its score (the visitors on the left), the logo 16 x 16 in the Genesis's colours: the NHL's 1993-94 logos for the cartridge's teams, a roster set's own logo (art/logos/dark, rgba or its logo) for its teams. A game rule: online, the host's.",
            "The players drawn with NHL 95 PC's pictures, as the NHL 94 Genesis ROM's pcsprites mod draws them on a real cartridge: each jersey in one of a few shared templates with its own 15 colours and a crest, the box men, the face off's close-up, the benches and centre ice in the template's colours, and the select-sides screen's jersey choice (home, away and the team's alternates). Each jersey in its own template where the data has one, else in its nearest base template. Needs the data the ROM's build makes (its output/pcs folder, from your NHL 95 PC disc): a pcs folder in the roster set's folder, or beside the program, made for those teams. A game rule: online, the host's.",
            "How long a goalie may hold the puck before the whistle (NOSE4Web; the cartridge's 2.3 s).",
            "How long a goalie who catches the puck in a dive may hold it after he is up, before the whistle (the cartridge: at once).",
            "How far a goalie you control may go to either side of the net (the cartridge's 36).",
            "How far out of the net a goalie you control may come without the puck: from centre ice, so a smaller number is farther out (the cartridge's 231).",
            "How far up the ice a goalie you control may carry the puck before the whistle: from centre ice, so a smaller number is farther (the cartridge's 170).",
            "With line changes on: the energy a skater loses on the ice every 128 frames (the cartridge's 33). 16 is the least: below it a rested player's endurance bonus outgrows the loss.",
            "With line changes on: the energy a player gets back each frame on the bench (the cartridge's 9).",
            "With line changes on: the energy a C-button speed burst costs (the cartridge's 5%).",
            "The C-button speed burst's push. By energy: the cartridge's, up to 32 when fresh, less when tired. Same for all: 32, tired or not.",
            "How much speed a stopping skater loses each frame (the cartridge's 150): more stops and turns sharper, less slides longer.",
            "How many seconds each penalty minute keeps a player in the box, for shorter periods. The statistics still show the usual minutes.",
            "How long the line change box before a faceoff stays open, the same for both teams (the cartridge: the home team 10 s, the visitors 6 s).",
            "How far hot and cold swing a player's ratings each game (the cartridge rolls -9 to +8 for each).",
            "How long B is held before you take the goalie, in the pad's hold timer counts (the cartridge's 17).",
            "With line changes on: no energy is ever lost, from skating, hits or holds.",
            "With line changes on: skating on the ice costs no energy; hits, holds and speed bursts still can.",
            "How far the puck slides: it loses 1/512 of its speed a frame in the cartridge (1/256 less far, 1/1024 farther, 1/2048 much farther).",
            "The weight the lightest players show as, plus 8 lb a step (140 to 260 in the cartridge), for rosters of another era. The screens only.",
            "How strict the referee is with holding, hooking, tripping, charging, roughing and goalie interference: very lenient calls about half as many, very strict about twice.",
            "Whether a team can be called while the other team's penalty is delayed. The cartridge never calls it (a known bug).",
            "A shootout's shooters come from each team's Sc1 line (the roster's), not the NLC line.",
            "With line changes on: the energy a skater loses when knocked down (the cartridge: none).",
            "With line changes on: the energy a skater loses when a hold or hook catches him (the cartridge: none).",
            "What a hit that would injure does: the cartridge's (the checker's Fighting picks period or game), never (just a fall), every injury for the period, every one for the game, or the penalty with no injury (he lies down a while and skates on).",
            "With line changes on, at even strength the computer sends out its most rested of its three lines, whatever the other team has on (the cartridge matches lines, so its Chk line hardly plays).",
            "In the last 2:00 of a close third period (within a goal) everyone on the ice plays half a rating point better, Aggression aside. It starts and ends at the next faceoff or change.",
            "The ice wears through each period: the puck slows a little more as the period goes on, up to a quarter more at its end, fresh after each intermission.",
            "The game clock, the penalty clocks and the shootout clock count true seconds, not the cartridge's 2.5 times as fast: a 20-minute period takes 20 minutes.",
            "With Fighting on: who gets the instigator's minor. Sometimes = as Fighting has it (NHL 93: one fight in four; NHL 92: a shoulder checker who starts it). Every fight: the player who started it. Never: no instigator minors.",
            "With Fighting on: how many fights a player may have in a game. Past it he fights no more that game.",
            "With Fighting on: how often the fight's loser is hurt. By checking = as Fighting has it (the winner's Checking out of 60).",
            "With Fighting on: how long a fighter sits in the box, whatever the 5 minutes the statistics show.",
            "With Fighting on: the two fighting majors no longer cancel out, so each team plays a skater short while its fighter sits (4 on 4).",
            "With Fighting on: the fight's winner's team plays better at Agility and Speed for 90 seconds of game clock, from the next faceoff or change.",
            "A hit that injures a player is called Elbowing, Kneeing or Boarding, at random, not always Roughing. The same 2 minutes; the statistics show the name.",
            "A skater out injured is not one of his team's shootout shooters: the same place on the next line takes his turn.",
            "Overtime with fewer skaters: 4 on 4 or 3 on 3, in every overtime. A penalty takes one more off, never below 3 skaters (so in 3 on 3 it gives no power play). At 5 on 5 the roster set's format.ini overtime_skaters plays instead, in the regular season and exhibitions only (playoffs 5 on 5).",
            "How long a regular season overtime lasts (the cartridge's 10:00). Playoff overtime stays a full period.",
            "How strong the computer is: each step raises the computer team's ratings and lowers yours a little as players come on the ice, and from 3 it shoots, hits and reacts more. 1 Human-like and up play the Human-like computer (with CPU opponent Original); 9 and 10 pull the goalie 30 seconds earlier. 6 Pro, 10 All-Star. Custom: the Custom difficulty page's values; that page also holds Catch-up, Auto level and Referee leans (every step). Only a pad against the computer. Original: the cartridge's.",
            "While the computer is two goals or more behind, +2 to its ratings (from the next line change). Off: the cartridge's.",
            "Each play mode (exhibition and shootout, playoffs, season) keeps its own step in the game's save RAM, starting at the Difficulty row: a win by 3 goals or more moves it up one, a loss by 3 or more down one. Changing the Difficulty row starts every mode at it again. Not with Custom. Off: the cartridge's (nothing saved).",
            "The referee leans to you: fewer penalties called on the computer's checks, more on yours. Off: the cartridge's.",
            "How the Custom group values change the ratings. Blended: +5 lifts the group as the difficulty steps do at that strength (weak players rise most, stars stay the best; defencemen and goalies change more than forwards), -5 cuts it that way. Flat: the value is added to every rating in the group as it is.",
            "The computer team's offence ratings (shot power and accuracy, stickhandling, passing, offensive awareness), -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "The computer team's defence ratings (agility, checking, defensive awareness), -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "Every rating of the computer's goalie, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "The computer team's speed and endurance, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "Your team's offence ratings (shot power and accuracy, stickhandling, passing, offensive awareness), -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "Your team's defence ratings (agility, checking, defensive awareness), -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "Every rating of your goalie, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "Your team's speed and endurance, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "The computer's shoot or pass odds: more shots, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "The computer's checking, on top of its defence value, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "The computer's offensive and defensive awareness, on top of its group values, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "The computer's endurance, so its best lines stay on longer, -10 to +10, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' agility rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' speed rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' offensive awareness rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' defensive awareness rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' shot power rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' checking rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' stickhandling rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' shot accuracy rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' endurance rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' shoot / pass rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to the computer's skaters' passing rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' agility rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' speed rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' offensive awareness rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' defensive awareness rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' shot power rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' checking rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' stickhandling rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' shot accuracy rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' endurance rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' shoot / pass rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "Added to your skaters' passing rating, -10 to +10, on top of the group values, while Difficulty is Custom. 0: the cartridge's.",
            "At a face-off the screen stays black until the rink and its players are drawn, then fades in. Off: as on the cartridge, the fade starts a few frames early and shows the last of the old picture, then the rink without its players (longer with the cartridge's slowdown). As the NHL 94 Genesis ROM's Black until the face-off is drawn mod.",
            "On the scouting report's matchups, a new pair of pictures (the team logos to the first players, one pair to the next) appears in its own colours from its first frame. Off: as on the cartridge, the new pictures show for a frame in the colours of the pictures before them. As the NHL 94 Genesis ROM's Matchup pictures without colour flashes mod.",
            "When a penalty is called, a player's name too long for the scoreboard's message line is shortened as NHL 95 PC does: First Last, else F. Last, else Last, else Last cut, so it stays inside the line and leaves no letters behind. Off: as on the cartridge, a roster set's long name runs past the frame. The cartridge's own names all fit. As the NHL 94 Genesis ROM's Long names fit the penalty line mod.",
            "With PC player sprites on: the two centres in the face off's close-up wear their own jerseys as NHL 95 PC's players do: jersey, yoke, arm and waist stripes, pants, socks and helmet each in the team's own colours, and the front player wears his jersey's crest. PC jerseys, full-colour crest: the crest drawn in the logo's own colours (the picture only; the game plays as PC jerseys). Cartridge: both through one table of the two teams' colours. As the NHL 94 Genesis ROM's Face-off close-up in PC jerseys mod.",
            "With PC player sprites on: the last man on each bench is the team's backup goalie, cap and pads on, legs out in front, in the team's jersey template like the other bench men (AdamCatalyst's goalie, after slapshot67's). He still takes a drink. Off: nine skaters. As the NHL 94 Genesis ROM's Coach and backup goalie mod.",
            "A roster set's centre ice, as the NHL 94 Genesis ROM's league mod (Centre ice crest) draws it on a real cartridge. Upright: the set's crest (art/ice) in the game's 24 tiles. Turned as arena: the crest turned as the arena paints it (art/ice/turned). Realistic: the team's real logo in the game's own circle, red line and dot (art/ice/realistic). Realistic + text: the whole circle with the arena's lettering (art/ice/full). A team with no picture of that kind keeps its upright crest; the cartridge's rosters: theirs. The game restarts to change it. A game rule: online, the host's." };
        for (int k = 0; k < CD_ROWS; k++) game_help[k] = hp[k];
        game_help[CD_ROSTERS] = "Who plays: the cartridge's rosters (1992-93 at the trade deadline), the Sega CD's (1992-93 after the expansion draft), or 1993-94's on opening night or after the trade deadline, or a set of rosters in the rosters folder (the game restarts to change them).";
        game_help[CD_ROSTERMENU] = "A Rosters line on the game's own setup menu, under Play Mode, to choose the rosters there (not in an online game).";
        game_help[CD_MUSIC] = "Where the songs come from: the cartridge or the Sega CD disc.";
        game_help[CD_CROWD] = "The cartridge's crowd noise, which swells with the crowd meter.";
        game_help[CD_CROWD_CARTVOL] = "How loud the cartridge's crowd is.";
        game_help[CD_CROWD_CD] = "The Sega CD disc's crowd bed (track 2).";
        game_help[CD_CROWD_CDVOL] = "How loud the Sega CD crowd is.";
        game_help[CD_ORGAN] = "Which music plays for the rink organ during a game. Genesis: the cartridge's FM songs, even with the Sega CD's music on. Sega CD: the disc's tracks of the same songs (the cartridge's where the disc has none). Genesis, Hammond: the cartridge's songs on a Hammond-style organ with an echo (each note again a third of a second later, softer, where the chip has a voice free), as the NHL 94 Genesis ROM's organ mod plays them.";
        game_help[CD_VOICE] = "Ron Barr's scouting lines from the disc; speech and music plays them over the scouting song.";
        game_help[CD_SCREENS] = "The opening screens: the cartridge's or the disc's.";
        game_help[CD_TITLE] = "The title page. Cartridge: NHL Hockey '94's. Sega CD: the disc's (with the disc). Deluxe Edition: NHL 94 Deluxe Edition, its logos and lock-up sliding in with their shadows as the cartridge brings in its own, in full colour: the 1993-94 picture with the cartridge's rosters, today's with a current roster set (its art from the deluxe-title folder beside the program). The cartridge's credits roll under it. As the NHL 94 Genesis ROM's Deluxe Edition title mod. Drawn only: the title's song, timing and Start are the cartridge's.";
        game_help[CD_INTRO] = "The disc's opening movie before the title.";
        game_help[CD_SPLIT] = "A side by side demo of the intro movie: the left half as the disc plays it, the right half de-dithered, colour enhanced and at 30 fps.";
        game_help[CD_SFX] = "Which game's sound effects play. Cartridge: its own. Sega CD: the disc's.";
        game_help[CD_SFXALL] = "The cartridge plays at most 5 FM notes and one sample at once, songs and sound effects together: a new sound cuts an older one, and a sample is refused while a higher priority one plays (the puck pickup most often). All sounds plays every sound, with the cartridge's own instruments and samples, on more channels. Only the sound changes.";
    }
    ob_game_set_help(game_help);
    ob_game_set_dimmed(row_dimmed);
    segacd_organ_start();                                 /* (the Rink organ's Genesis: before an extension's sound hooks, which call it) */
    ext_start();                                          /* (an extension's files looked for: native/ext.h) */
    fightrate_start();
    if (!fightrate_found93() || !fightrate_found96()) {   /* (the row says which files were not found) */
        static char fl[96];
        snprintf(fl, sizeof fl, "%s (%s)", cd_opts[CD_FIGHTRATE].label, !fightrate_found93() && !fightrate_found96() ? "no NHLPA 93 or NHL 96 PC found" : !fightrate_found93() ? "no NHLPA 93 cartridge found" : "no NHL 96 PC disc found");
        cd_opts[CD_FIGHTRATE].label = fl;
    }
    static const char *const fight_cheat[2] = { "off", "on" };
    cd_opts[CD_FIGHTCHEAT] = (ob_game_opt){ "debug_fight_cheat", "Debug: typed codes", fight_cheat, 2, 0, 0, 4 };
    static const char *const debug_per[2] = { "off", "on" };
    cd_opts[CD_DEBUGPER] = (ob_game_opt){ "debug_period_lengths", "Debug: period lengths", debug_per, 2, 0, 0, 4 };
    cd_opts[CD_WHITEICE] = (ob_game_opt){ "white_ice", "White ice", cd_off_on, 2, 0, 0, 4 };
    static const char *const floor_look[2] = { "Genesis", "PC" };
    cd_opts[CD_BENCHFLOOR] = (ob_game_opt){ "bench_floor", "Bench/box floor", floor_look, 2, 0, 0, 4 };   /* (picture only: each machine its own) */   /* (the PC games' white rink in place of the cartridge's pale cyan) */
    cd_opts[CD_RINKLINES] = (ob_game_opt){ "rink_lines", "Rink lines", rink_pick, 5, 0, 0, 4 };   /* (picture only: each machine its own; League's first) */
    cd_opts[CD_ARENAS].choices = arena_pick; cd_opts[CD_ARENAS].nchoices = 3; cd_opts[CD_ARENAS].def = 0;   /* (League's first: roster_rows) */
    cd_opts[CD_LINES].choices = lines_pick; cd_opts[CD_LINES].nchoices = 3; cd_opts[CD_LINES].def = 0;
    static const char *const btn_sets[4] = { "Genesis", "PlayStation", "Xbox", "Auto" };
    cd_opts[CD_BTNICONS] = (ob_game_opt){ "button_icons", "Button icons", btn_sets, 4, 0, 0, 4 };   /* (picture only: each machine its own) */
    cd_opts[CD_SKINTONES] = (ob_game_opt){ "skin_tones", "Skin tones", cd_off_on, 2, 0, 0, 4 };   /* (picture only: each machine its own) */
    static const char *const face_look[2] = { "cartridge", "PC" };
    cd_opts[CD_FOFACES] = (ob_game_opt){ "closeup_faces", "Close-up faces", face_look, 2, 0, 0, 4 };   /* (picture only: each machine its own) */
    cd_opts[CD_SMOOTHFADE] = (ob_game_opt){ "smooth_fades", "Smooth fades", cd_off_on, 2, 0, 0, 4 };   /* (picture only: each machine its own) */
    static const char *const sb92_look[2] = { "Genesis colours", "full colour" };
    cd_opts[CD_SB92COLOUR] = (ob_game_opt){ "score_box_logos", "Score box logos", sb92_look, 2, 0, 0, 4 };   /* (picture only: each machine its own) */
    static const char *const shape[2] = { "4:3", "16:9" };
    cd_opts[CD_NOSE] = (ob_game_opt){ "nose4web", "Tick on these pages", nose_names, 4, 0, 1, 1 };   /* (the fixes: their rows' values make the rule bytes) */
    for (int f = 0; f < FIX_COUNT; f++) cd_opts[CD_FIX0 + f] = (ob_game_opt){ fix_rows[f].key, fix_rows[f].label, cd_off_on, 2, 0, 1, 1 };   /* (on the NOSE4Web pages) */
    static const char *const dots_names[3] = { "league's", "off", "on" }, *const icing_names[3] = { "league's", "touch", "hybrid" };
    cd_opts[CD_FIX0 + FIX_FODOTS].choices = dots_names; cd_opts[CD_FIX0 + FIX_FODOTS].nchoices = 3;      /* (the league rules: the roster set's */
    cd_opts[CD_FIX0 + FIX_HYBRIDICING].choices = icing_names; cd_opts[CD_FIX0 + FIX_HYBRIDICING].nchoices = 3;   /* format.ini [rules] unless set) */
    cd_opts[CD_WIDESCREEN] = (ob_game_opt){ "widescreen", "Widescreen", shape, 2, host.widescreen ? 1 : 0, 0, 4 };   /* (each machine its own: wide.c) */
    static const char *const photo_kinds[4] = { "off", "Genesis colours", "full colour", "cartridge colours" };
    cd_opts[CD_PCPHOTOS] = (ob_game_opt){ "pc_photos", "Colour player photos", photo_kinds, 4, 1, 0, 4 };
        game_help[CD_FIGHTCHEAT] = "A debug aid: with this on, type a code on the keyboard during a game. FIGHT: the next check between two skaters starts a fight (Fighting must be on). HOMEGOAL / AWAYGOAL: a goal for that team. PSHOT: a penalty shot. PENALTY: a random minor penalty. INJURY: a random injury. Each happens once, then waits to be typed again. Off in online play.";
        game_help[CD_DEBUGPER] = "A debug aid: with this on, the setup menu's Per. Length also offers 30 Seconds and 5 Seconds. Off in online play.";
        game_help[CD_WHITEICE] = "The PC games' white rink instead of the pale cyan one.";
        game_help[CD_BENCHFLOOR] = "The floors of the benches, the penalty boxes and the timekeeper's stall: the Genesis's (the ice's colour) or NHL 95 PC's greys. Drawn only: play is unchanged.";
        game_help[CD_SKINTONES] = "Each player's face in his own skin tone (the roster set's skin.csv; the 1993-94 rosters a short list of their own), on the rink and in the face-off close-up, as NHL 94 Rewind has its players. Off: every player in the team's one skin colour, as the cartridge. Drawn only: play is unchanged.";
        game_help[CD_SMOOTHFADE] = "Fades to and from black in full colour: the whole picture dims or brightens evenly, in the same time as the cartridge's fade. Off: the cartridge's fade, which can only step each colour's red, green and blue one at a time, so colours change hue on the way. Drawn only: play is unchanged.";
        game_help[CD_SB92COLOUR] = "The two logos in the NHL 92 score box (Score box: NHL 92). Full colour: each team's logo as the roster set has it, 16 x 16 at the game's own pixels, in all its colours. Genesis colours: the logo in the colours the Genesis already has on screen (the team's, the crowd's or the rink's, one set for each quarter of the logo), as the NHL 94 Genesis ROM's scorebox92 mod draws it on a real cartridge, so a colour none of them has is lost (Florida's navy and tan). Drawn only: play is unchanged.";
        game_help[CD_FOFACES] = "The face-off close-up's two players' faces. PC: NHL 95 PC's shading (a light front, a cheek, a redder neck behind the jaw, the darkest jaw, a soft dark red eye), in each player's own skin tone when Skin tones is on. Cartridge: the cartridge's two shades. Only with the close-up in the PC jerseys (Face-off close-up), which this needs the PC sprites' data for. Drawn only: play is unchanged.";
        game_help[CD_BTNICONS] = "The buttons the game's screens show (the instant replay's panel and its options, the line change box, name entry, the roster's Switch Teams): the Genesis pad's, a PlayStation's or an Xbox's, by position (A is Square / X, B Cross / A, C Circle / B, Start Options / Menu). Auto: as the pad last pressed (a keyboard or a Sega pad: Genesis). Drawn only: play is unchanged.";
        game_help[CD_RINKLINES] = "The rink's markings. Cartridge: as the game draws them (dotted red and blue lines, dithered crease). Solid: the same lines and circles drawn solid, the crease a plain light blue. Today's: solid, with today's end zones (hash marks, L marks at the dots, the trapezoid behind the net, the crease cut straight at the posts). Today's dotted: today's end zones on the cartridge's own dotted lines and crease. League's: as the roster set's format.ini says (rink cartridge, solid or modern; the cartridge's where it says nothing). Drawn only: play is unchanged.";
        game_help[CD_PCPHOTOS] = "Player photos in colour. Genesis colours: as a Genesis could show them (the Genesis greys in colour, as the cartridge's colour faces). Full colour: a roster set's full-colour photos where it has them (art/photos/full), else the Genesis colour ones. Cartridge colours: what one Genesis palette line can show (15 colours: 12 for the player, 3 for the backdrop, dithered), from a roster set's art/photos/cart, else the Genesis colour ones.";
    cd_opts[CD_BOX] = (ob_game_opt){ "box_intro", "Box at start (experimental)", ob_box_show_names, 3, 1, 0, 4 };
    game_help[CD_NOSE] = "Ticks every NOSE4Web fix on the pages below at once, as the ROM's and NHL9X Studio's Tick all / Recommended / None do. Recommended: all but the runaway speed (a fun bug), the league rules and the instigator. All: every one. Off: none. Custom: the rows as you set them. (Found by the NHL94 Match Viewer project, brought to NHL 94 ROMs by NOSE4Web, Tickenest; each written here from its description.)";
    for (int f = 0; f < FIX_COUNT; f++) game_help[CD_FIX0 + f] = fix_rows[f].help;
    game_help[CD_BOX] = "The game's retail box in 3D as the program starts (experimental, from your own scans in box-art): take out the manual and the cartridge and put it in the console. First launch: once, then only from View Manual & Materials. Every launch: each time. Off: straight to the game.";
    segacd_start();
    sfxall_start();                                       /* (after segacd_start: it follows the game's sound events after it) */
    cardcolor_start();
    segacd_intro_hook = intro_hook;
    fight_cheat_hook = native_fight_cheat_take;
    debugcodes_init(debug_offline);           /* (debug: FIGHT typed, mods/fight/fight.c's checkfight) */
    ext_n = ext_rows(&ext_r);                             /* (an extension's rows, after this game's own: native/ext.h) */
    if (ext_n > EXT_ROWS_MAX) ext_n = EXT_ROWS_MAX;
    if (CD_OPTS + ext_n > OB_GAME_OPTS_MAX) ext_n = OB_GAME_OPTS_MAX - CD_OPTS;
    if (ext_n < 0) ext_n = 0;
    for (int k = 0; k < ext_n; k++) {
        const ext_row *xr = &ext_r[k];
        int def = xr->def;
        if (xr->rule >= 0 && xr->rule < RULE_COUNT) {      /* (a rule's row starts at the rule's value in settings.ini, as the page's own) */
            char key[64];
            snprintf(key, sizeof key, "rules.%s", xr->key);
            int i = option_index(key);
            if (i >= 0 && F.opt_values) def = F.opt_values[i];
        }
        cd_opts[CD_OPTS + k] = (ob_game_opt){ xr->key, xr->label, xr->choices, xr->nchoices, def, xr->net, xr->group };
        if (CD_OPTS + k < (int)(sizeof game_help / sizeof game_help[0])) game_help[CD_OPTS + k] = xr->help;   /* (the page reads game_help as it shows a row) */
    }
    for (int k = 0; k < CD_OPTS; k++)                     /* (a new install's choice an extension may give a row of the game's own) */
        if (cd_opts[k].key) { int d = ext_row_default(cd_opts[k].key, cd_opts[k].def); if (d >= 0 && d < cd_opts[k].nchoices) cd_opts[k].def = d; }
    more_n = ext_more_rows(&more_r);                      /* (the game's own rows an extension gives more choices: native/ext.h) */
    if (more_n > (int)(sizeof more_idx / sizeof more_idx[0])) more_n = (int)(sizeof more_idx / sizeof more_idx[0]);
    for (int k = 0; k < more_n; k++) {
        more_idx[k] = -1;
        for (int x = 0; x < CD_OPTS; x++)
            if (cd_opts[x].key && !strcmp(cd_opts[x].key, more_r[k].key) && more_r[k].nchoices >= cd_opts[x].nchoices) {
                more_idx[k] = x;
                cd_opts[x].choices = more_r[k].choices;
                cd_opts[x].nchoices = more_r[k].nchoices;
                if (more_r[k].help) game_help[x] = more_r[k].help;
            }
    }
    /* the presets: a quick select over the rows below (each row stays free to change; the row then reads Custom).
     * Cartridge = every row at its default; Sega CD = everything the disc gives, as the disc has it; Recommended =
     * the cartridge's game with the disc's presentation. -1 would leave a row alone (a new row starts there). */
    static signed char pv[3][CD_OPTS + EXT_ROWS_MAX];
    for (int p = 0; p < 3; p++) for (int k = 0; k < CD_OPTS; k++) pv[p][k] = p == 1 ? 1 : 0;   /* Cartridge 0, Sega CD 1 */
    pv[1][CD_DEDITHER] = pv[1][CD_SMOOTH] = pv[1][CD_COLOUR] = pv[1][CD_MOVIELOOK] = 0;            /* (the movie as the disc has it) */
    pv[1][CD_SPLIT] = 0;                                                       /* (the 50/50 demo: off in every preset) */
    pv[1][CD_VOICE] = 1;
    pv[1][CD_PCPHOTOS] = 0;                                                    /* (not the disc's: the PC games') */
    pv[1][CD_WEIGHT] = 0;                                                      /* (the weight bug fix: the disc has the bug too; on in Recommended, Abdul 2026-12-04) */
    pv[1][CD_FIGHTRATE] = 0;                                                   /* (the fighters' ratings: not the Sega CD's; on in Recommended, they matter only with Fighting on) */
    pv[2][CD_FIGHTRATE] = 1;
    pv[1][CD_FAKESHOT] = pv[1][CD_FAKESHOT + 1] = 0;                          /* (NHL 95 Genesis's moves: not the Sega CD's) */
    pv[1][CD_SHOTBLOCK] = 0; pv[2][CD_SHOTBLOCK] = 1;                          /* (NHL 95's shot blocks: not the Sega CD's; NHL 95 PC's in Recommended) */
    pv[0][CD_LINES] = pv[1][CD_LINES] = 0; pv[2][CD_LINES] = 2;               /* (League's in the originals; NHL 95 PC's 4 lines in Recommended, as both ROM Recommendeds) */
                                                                               /*  pad, A no longer the one-timer pass but the PC's line change) */
    pv[1][CD_TICKER] = 0;                                                      /* (pregame highlights: not the Sega CD's; off in Recommended too, it changes the other games' scores) */
    pv[1][CD_FIGHT] = 0;                                                       /* (NHL 93's fights: not the Sega CD's; off in Recommended too until tried) */
    pv[0][CD_SEASON] = pv[1][CD_SEASON] = 0; pv[2][CD_SEASON] = 1;            /* (season mode: on in Recommended, as both ROM Recommendeds) */
    pv[1][CD_EXTRABTN] = 0; pv[2][CD_EXTRABTN] = 1;                            /* (extra buttons: not the disc's; on in Recommended, they do nothing until mapped) */
    pv[1][CD_SFXALL] = 0;                                                      /* (the Sound limit: the cartridge's in Cartridge and Sega CD, all sounds in Recommended) */
    pv[2][CD_SFXALL] = 1;
    pv[1][CD_FIGHTCHEAT] = 0;                                                  /* (the debug aid: off in every preset) */
    pv[0][CD_DEBUGPER] = pv[1][CD_DEBUGPER] = pv[2][CD_DEBUGPER] = 0;
    pv[0][CD_BENCHFLOOR] = pv[1][CD_BENCHFLOOR] = 0; pv[2][CD_BENCHFLOOR] = 1;   /* (NHL 95 PC's floors: on in Recommended only) */
    pv[0][CD_RINKLINES] = pv[1][CD_RINKLINES] = pv[2][CD_RINKLINES] = 0;   /* (League's in every preset: the cartridge's markings unless the set's format.ini says) */
    pv[0][CD_SKINTONES] = pv[1][CD_SKINTONES] = 0; pv[2][CD_SKINTONES] = 1;   /* (each player's own skin: on in Recommended, Abdul 2026-12-12) */
    pv[0][CD_SB92COLOUR] = pv[1][CD_SB92COLOUR] = 0; pv[2][CD_SB92COLOUR] = 1;   /* (the score box's logos in full colour in Recommended, Abdul 2026-12-14) */
    pv[0][CD_FOFACES] = pv[1][CD_FOFACES] = 0; pv[2][CD_FOFACES] = 1;   /* (NHL 95 PC's close-up faces: PC in Recommended, Abdul 2026-12-13) */
    pv[0][CD_BTNICONS] = pv[1][CD_BTNICONS] = 0; pv[2][CD_BTNICONS] = 3;   /* (the Genesis's in the originals, the pad in use in Recommended) */   /* (the cartridge's markings in every preset) */
    pv[0][CD_ARENAS] = pv[1][CD_ARENAS] = pv[2][CD_ARENAS] = 0;   /* (League's in every preset: the cartridge's rink unless the roster set's format.ini says arenas) */
    pv[0][CD_SCORE92] = pv[1][CD_SCORE92] = 0; pv[2][CD_SCORE92] = 1;   /* (NHL 92's score box: on in Recommended, as the ROM's all-mods build) */
    pv[0][CD_PCSPRITES] = pv[1][CD_PCSPRITES] = 0; pv[2][CD_PCSPRITES] = 1;
    pv[0][CD_BENCHSTAFF] = pv[1][CD_BENCHSTAFF] = 0; pv[2][CD_BENCHSTAFF] = 1;   /* (the ROM's benchstaff: on in Recommended only) */
    pv[0][CD_FADEHOLD] = pv[1][CD_FADEHOLD] = 0; pv[2][CD_FADEHOLD] = 1;   /* (the ROM's fadehold: on in Recommended only) */
    pv[0][CD_MATCHUPSYNC] = pv[1][CD_MATCHUPSYNC] = 0; pv[2][CD_MATCHUPSYNC] = 1;   /* (the ROM's matchupsync: on in Recommended only) */
    pv[0][CD_PENNAME] = pv[1][CD_PENNAME] = 0; pv[2][CD_PENNAME] = 1;   /* (the ROM's penname: on in Recommended only) */
    for (int k = 0; k < CD_DF_ROWS; k++) pv[0][CD_DIFFICULTY + k] = pv[1][CD_DIFFICULTY + k] = pv[2][CD_DIFFICULTY + k] = 0;   /* (the difficulty ladder: Original in every preset) */
    pv[0][CD_FACEOFFPC] = pv[1][CD_FACEOFFPC] = 0; pv[2][CD_FACEOFFPC] = 2;   /* (the close-up in the PC's jerseys: on in Recommended, Abdul 2026-12-12; full-colour crest 12-13) */
    pv[0][CD_ICECREST] = pv[1][CD_ICECREST] = pv[2][CD_ICECREST] = 0;   /* (the set's upright crest in every preset, as the ROM's presets) */   /* (the ROM's PC sprites: off in Cartridge and Sega CD, on in Recommended) */
    pv[0][CD_CPU] = pv[1][CD_CPU] = 0; pv[2][CD_CPU] = 2;            /* (the cartridge's computer player in the originals, Human-like in Recommended, as the ROM's cpu mod) */
    pv[0][CD_NOSE] = pv[1][CD_NOSE] = 0; pv[2][CD_NOSE] = 1;      /* (the NOSE4Web fixes: the recommended ones in Recommended, none in the originals) */
    for (int f = 0; f < FIX_COUNT; f++) { pv[0][CD_FIX0 + f] = pv[1][CD_FIX0 + f] = 0; pv[2][CD_FIX0 + f] = (signed char)fix_rows[f].recommended; }
    pv[2][CD_FIX0 + FIX_FODOTS] = pv[2][CD_FIX0 + FIX_HYBRIDICING] = 0;   /* (the league rules: the league's in every preset) */
    pv[1][CD_SMOOTHFADE] = 0; pv[2][CD_SMOOTHFADE] = 1;                     /* (the Genesis's and the Sega CD's fade in Cartridge and Sega CD; true colour in Recommended) */
    pv[1][CD_WHITEICE] = 0;                                                    /* (the PC games' look: not the Sega CD's; off in Recommended too, it is a taste) */
    pv[2][CD_PCPHOTOS] = 1;
    pv[0][CD_BOX] = pv[1][CD_BOX] = 0; pv[2][CD_BOX] = 1;                     /* (Box at start: off as the originals, first launch in Recommended) */
    pv[1][CD_WIDESCREEN] = 0;                                                  /* (16:9 in Recommended; the cartridge's and the disc's 4:3) */
    pv[2][CD_WIDESCREEN] = 1;
    pv[0][CD_ROSTERS] = pv[2][CD_ROSTERS] = 0; pv[1][CD_ROSTERS] = 1;          /* (the cartridge's rosters but in Sega CD, the disc's) */
    pv[0][CD_ROSTERMENU] = pv[1][CD_ROSTERMENU] = 0; pv[2][CD_ROSTERMENU] = 1;  /* (Abdul: on in Recommended only; the originals' menus as they were) */
    static const int disc_look[] = { CD_VOICE, CD_SCREENS, CD_TITLE, CD_INTRO, CD_SFX, CD_PHOTOS, CD_CAREER };
    for (size_t k = 0; k < sizeof disc_look / sizeof *disc_look; k++) pv[2][disc_look[k]] = 1;
    pv[2][CD_TITLE] = 2;                                   /* (the Deluxe Edition title in Recommended, as both ROM Recommendeds: Abdul 2026-12-13) */
    pv[0][CD_CROWD] = pv[2][CD_CROWD] = 1; pv[1][CD_CROWD] = 0;                 /* (the cartridge's bed: on in Cartridge and Recommended, off on the Sega CD) */
    pv[0][CD_CROWD_CD] = 0; pv[1][CD_CROWD_CD] = 1; pv[2][CD_CROWD_CD] = 1;     /* (the disc's: on in Sega CD and Recommended) */
    for (int p = 0; p < 3; p++) pv[p][CD_CROWD_CARTVOL] = pv[p][CD_CROWD_CDVOL] = CROWD_VOL_100;   /* (100%) */
    pv[0][CD_ORGAN] = 0; pv[1][CD_ORGAN] = pv[2][CD_ORGAN] = 1;              /* (the organ: the cartridge's in Cartridge, the disc's in Sega CD and Recommended) */   /* (100%; the PC's off in all, its reactions the cartridge's, the organ at the cartridge's moments) */
    pv[2][CD_DEDITHER] = OB_POSTFX_LIVE;                                       /* (the movie without the dither) */
    pv[2][CD_MOVIELOOK] = 1;                                                   /* (its own look: soft CRT unless changed on Scaling (Movie)) */
    for (int k = 0; k < CD_ROWS; k++) if (!strcmp(cd_rows[k].key, "cd_clear_shots") || !strcmp(cd_rows[k].key, "cd_password")) pv[2][k] = 1;   /* (the two fixes, as the ROM's Recommended) */
    /* Recommended = Abdul's own settings (Abdul 2026-12-01: "my current settings should be recommended"; again 2026-12-05 from his
     * settings, the rosters aside: the cartridge's sound effects, its crowd at 100%), but for the Debug rows and the Sega CD's 50/50
     * movie demo, off in every preset */
    static const char *const abdul[][2] = {
        { "cd_corners", "on" }, { "cd_penalty_shot_box", "on" }, { "cd_colours", "on" }, { "fighting", "hybrid" },
        { "fake_shot", "NHL 95 Genesis" }, { "drop_pass", "NHL 95 Genesis" },
        { "ticker_highlights", "from the pregame" },
        { "cd_music", "Sega CD" }, { "cd_voice", "speech and music" }, { "cd_dedither", "cached" },
        { "cd_smooth", "30 fps" }, { "cd_colour", "enhanced" }, { "white_ice", "on" },
        { "cd_sfx", "cartridge" }, { "crowd_cd_vol", "15%" }, { "weight_fix", "NOSE4Web" },
    };
    for (size_t a = 0; a < sizeof abdul / sizeof *abdul; a++)
        for (int k = 0; k < CD_OPTS; k++)
            if (cd_opts[k].key && !strcmp(cd_opts[k].key, abdul[a][0]))
                for (int c = 0; c < cd_opts[k].nchoices; c++) if (!strcmp(cd_opts[k].choices[c], abdul[a][1])) pv[2][k] = (signed char)c;
    for (int k = 1 + ROSTERS_BUILTINS; k < cd_opts[CD_ROSTERS].nchoices; k++)   /* (his roster set, Current, where the rosters folder has it) */
        if (strstr(cd_opts[CD_ROSTERS].choices[k], "Current")) { pv[2][CD_ROSTERS] = (signed char)k; break; }
    for (int k = 0; k < ext_n; k++) {                     /* (an extension's rows: their own value in each preset) */
        pv[2][CD_OPTS + k] = ext_r[k].preset[EXT_PRESET_RECOMMENDED];
        pv[0][CD_OPTS + k] = ext_r[k].preset[EXT_PRESET_CARTRIDGE];
        pv[1][CD_OPTS + k] = ext_r[k].preset[EXT_PRESET_SEGACD];
    }
    for (int k = 0; k < more_n; k++) {                    /* (the game's rows it gives more choices: its value where it has one) */
        if (more_idx[k] < 0) continue;
        if (more_r[k].preset[EXT_PRESET_RECOMMENDED] >= 0) pv[2][more_idx[k]] = more_r[k].preset[EXT_PRESET_RECOMMENDED];
        if (more_r[k].preset[EXT_PRESET_CARTRIDGE] >= 0) pv[0][more_idx[k]] = more_r[k].preset[EXT_PRESET_CARTRIDGE];
        if (more_r[k].preset[EXT_PRESET_SEGACD] >= 0) pv[1][more_idx[k]] = more_r[k].preset[EXT_PRESET_SEGACD];
    }
    static const ob_game_preset presets[3] = { { "Recommended", pv[2] }, { "Cartridge", pv[0] }, { "Sega CD", pv[1] } };
    /* the page's rows by what they change, on sub-pages (Abdul 2026-12-08: "sub pages ... say in each category how many are
     * selected"). The tree is the NHL 94 Genesis ROM's (its tools/catalog.js, copied to native/mods_catalog.json and made into
     * mods_tree.h by tools/mods_tree.py), so a ROM mod and its row sit in the same place in the ROM's menu, NHL9X Studio and
     * here (Abdul 2026-12-11). A row that is a ROM mod (row_mods[]) sits in that mod's section; the layout below gives the
     * rows' order and the section of the port's own rows. The rows keep their places in cd_opts (the ini keys, the presets,
     * online play); a row's group is its section */
    static const struct { const char *id, *title, *parent, *after; } own_secs[] = {   /* (the port's own: after the section named) */
        { "df-custom", "Custom difficulty", "computer", "computer" },   /* (the difficulty ladder's Custom rows and its add-ons: moved into its own page below) */
        { "df-rates-cpu", "Custom: CPU ratings", "computer", "computer" },
        { "df-rates-your", "Custom: your ratings", "computer", "computer" },
        { "referee", "Referee", "gameplay", "computer" },
    };
    static const struct { const char *id, *help; } sec_help[] = {
        { "rosters", "Which players, and the season mode." },
        { "rosterpack", "What a roster's season had: its rinks, their markings, the lines, faceoffs and icing." },
        { "gameplay", "Moves, lines and controls, fighting and the computer player." },
        { "moves", "Moves from the later games: fake shot, drop pass, shot blocking." },
        { "lines", "Line set-ups, the extra buttons of a six-button pad and the button icons." },
        { "fighting", "Fights, their ratings and the instigator's penalty." },
        { "computer", "How the computer opponent plays." },
        { "df-custom", "The Difficulty row's Custom: Custom scaling (Blended or Flat), each group's value for the computer and for you, and the computer's leans (they count while Difficulty is Custom); then Catch-up, Auto level and Referee leans, which count on every step." },
        { "df-rates-cpu", "The Difficulty row's Custom: each rating of the computer's skaters, on top of the group values." },
        { "df-rates-your", "The Difficulty row's Custom: each rating of your skaters, on top of the group values." },
        { "referee", "The referee's calls." },
        { "fixes", "Bugs in the cartridge, fixed: each its own row." },
        { "cartbugs", "Bugs found in the cartridge's code." },
        { "nose4web", "Fixes and options found by the NHL94 Match Viewer project and brought to NHL 94 ROMs by NOSE4Web (Tickenest)." },
        { "n4w-league", "Today's rules: the League's in every preset (the roster set's format.ini [rules] says)." },
        { "rink", "The ice, the players' look and the screen's shape." },
        { "scoreboard", "The score box, the ticker and the box at start." },
        { "sound", "Music and organ, effects, crowd and voice." },
        { "segacd", "What the Sega CD disc did differently." },
        { "developer", "Tools for testing." },
    };
    /* the rows that are the ROM's mods: the row's key, the mod (a row may stand for several, a mod's settings may be several rows) */
    static const struct row_mod row_mods[] = {
        { "cd_skating", "segacd-skating" }, { "cd_corners", "segacd-corners" }, { "cd_penalty_shot_box", "segacd-psbox" },
        { "cd_password", "segacd-fourway-play-fix" }, { "cd_clear_shots", "segacd-settings-fix" },
        { "cd_colours", "segacd-colours" }, { "cd_sounds", "segacd-sounds" }, { "cd_songs", "segacd-songs" },
        { "cd_period_end", "segacd-periodend" }, { "cd_screens", "segacd-screens" }, { "cd_screens", "segacd-ealogo" },
        { "cd_title", "segacd-screens" }, { "cd_title", "deluxetitle" }, { "cd_photos", "segacd-photos" }, { "cd_music", "msu" }, { "rink_organ", "organ" },
        { "fighting", "fight" }, { "fight_ratings", "fight" }, { "fake_shot", "fakeshot" }, { "drop_pass", "droppass" },
        { "ticker_highlights", "ticker" }, { "weight_fix", "nose4webweightfix" }, { "season_mode", "season" },
        { "shot_block", "shotblock" }, { "arena_rinks", "arenas" }, { "lines", "fourlines" }, { "cpu_opponent", "cpu" },
        { "score_box", "scorebox92" }, { "pc_sprites", "pcsprites" }, { "bench_staff", "benchstaff" }, { "fade_hold", "fadehold" }, { "matchup_sync", "matchupsync" }, { "pen_name", "penname" },
        { "difficulty", "difficulty" }, { "df_catchup", "difficulty" }, { "df_auto", "difficulty" }, { "df_ref", "difficulty" }, { "faceoff_pc", "pcsfaceoff" }, { "ice_crest", "expansion" }, { "pc_photos", "colourcards" },
        { "white_ice", "ice-white" }, { "bench_floor", "bench-floor" }, { "rink_lines", "rink-modern" },
        { "rink_lines", "rink-solid" }, { "n4w_goalie_hold", "nose4webgoalie" }, { "n4w_goalie_dive", "nose4webgoalie" },
        { "n4w_goalie_width", "nose4webgoalie" }, { "n4w_goalie_out", "nose4webgoalie" }, { "n4w_goalie_line", "nose4webgoalie" },
        { "n4w_goalie_delay", "nose4webgoalie" }, { "n4w_drain", "nose4webenergy" }, { "n4w_recovery", "nose4webenergy" },
        { "n4w_burst_cost", "nose4webenergy" }, { "n4w_burst_push", "nose4webenergy" }, { "n4w_turn", "nose4webenergy" },
        { "n4w_stamina", "nose4webenergy" }, { "n4w_skate_drain", "nose4webenergy" },
        { "n4w_penalty_seconds", "nose4webpenaltytime" }, { "n4w_line_box", "nose4weblinebox" },
        { "n4w_hot_cold", "nose4webhotcold" }, { "n4w_puck_friction", "nose4webpuckfriction" },
        { "n4w_base_weight", "nose4webbaseweight" }, { "n4w_referees", "nose4webreferees" },
        { "n4w_delayed_calls", "nose4webreferees" }, { "n4w_shootout_sc1", "nose4webshootoutsc1" },
        { "n4w_hit_energy", "nose4webhitenergy" }, { "n4w_hold_energy", "nose4webhitenergy" },
        { "n4w_injuries", "nose4webinjuries" }, { "n4w_rested_lines", "nose4webrestedlines" }, { "n4w_clutch", "nose4webclutch" },
        { "n4w_choppy_ice", "nose4webchoppyice" }, { "n4w_real_time", "nose4webrealtime" },
        { "n4w_instigator", "nose4webfightrules" }, { "n4w_fight_limit", "nose4webfightrules" },
        { "n4w_fight_injuries", "nose4webfightrules" }, { "n4w_fight_seconds", "nose4webfightrules" },
        { "n4w_fights_four", "nose4webfightrules" }, { "n4w_fight_momentum", "nose4webfightrules" },
        { "n4w_injury_names", "nose4webinjurynames" }, { "n4w_shootout_injured", "nose4webshootoutinj" },
        { "n4w_ot_skaters", "nose4webovertime" }, { "n4w_ot_length", "nose4webovertime" }, { "fix_comeback", "nose4webcomeback" },
        { "fix_aggression", "nose4webaggression" }, { "fix_power_play", "nose4webpowerplay" },
        { "fix_sweep_check", "nose4webbcheck" }, { "fix_penalty_shot_table", "nose4webpstable" },
        { "fix_awareness", "nose4webawareness" }, { "fix_runaway", "nose4webrunaway" },
        { "fix_penalty_shot", "nose4webpenaltyshot" }, { "fix_repeat_check", "nose4webrepeatcheck" },
        { "fix_line_change_freeze", "nose4webbenchhop" }, { "fix_give_and_go", "nose4webassist" },
        { "fix_regain_assist", "nose4webregainassist" }, { "fix_one_timer_assist", "nose4webonetimerassist" },
        { "fix_stick_saves", "nose4webstickshots" }, { "fix_short_handed", "nose4webshorthanded" },
        { "fix_rocket_pass", "nose4webrocketpass" }, { "fix_organ_after_pause", "nose4weborgan" },
        { "faceoff_dots", "nose4webfodots" }, { "icing", "nose4webhybridicing" }, { "fix_instigator", "nose4webinstigator" },
        { "fix_greenfan", "nose4webgreenfan" }, { "fix_no_icing", "nose4webnoicing" },
        { "fix_off_plays_sc1", "nose4webofflinesc1" }, { "fix_sniping", "nose4websniping" },
        { "fix_shot_scatter", "nose4webshotscatter" }, { "fix_centre_defence", "nose4webcentredefence" },
        { "fix_goalie_turn", "nose4webgoalieturn" }, { "fix_goalie_blade", "nose4webgoalieblade" },
        { "fix_blind_ring", "nose4webblindring" }, { "fix_crowd_bonus", "nose4webcrowd" }
    };
    #define N_ROW_MODS ((int)(sizeof row_mods / sizeof row_mods[0]))
    rm_tab = row_mods; rm_n = N_ROW_MODS; rm_cart = pv[0];   /* (frontend_mod_on: the Deluxe Edition title's credits) */
    for (int k = 0; k < CD_OPTS + EXT_ROWS_MAX; k++)        /* (the pictures' mods, row_preview) */
        for (int q = 0; cd_opts[k].key && q < N_ROW_MODS; q++)
            if (!strcmp(row_mods[q].key, cd_opts[k].key)) row_pic_mod[k][row_pic_mod[k][0] ? 1 : 0] = row_mods[q].mod;
    ob_game_set_preview(row_preview);
    enum { SECS_MAX = OB_GAME_SECTIONS_MAX };
    static ob_game_section secs[OB_GAME_SECTIONS_MAX];
    static const char *ids[OB_GAME_SECTIONS_MAX];
    int nsecs = 0;
    #define SEC_FIND(id) ({ int f_ = -1; for (int q_ = 0; (id) && q_ < nsecs; q_++) if (!strcmp(ids[q_], (id))) { f_ = q_; break; } f_; })
    #define SEC_ADD(id_, title_, parent_) do { if (nsecs < SECS_MAX) { const char *h_ = NULL; \
        for (int q_ = 0; q_ < (int)(sizeof sec_help / sizeof sec_help[0]); q_++) if (!strcmp(sec_help[q_].id, (id_))) h_ = sec_help[q_].help; \
        secs[nsecs] = (ob_game_section){ (title_), SEC_FIND(parent_), h_ }; ids[nsecs++] = (id_); } } while (0)
    for (int t = 0; t < MT_SECTIONS; t++) {
        SEC_ADD(mt_sections[t].id, mt_sections[t].title, mt_sections[t].parent);
        for (int o = 0; o < (int)(sizeof own_secs / sizeof own_secs[0]); o++)
            if (!strcmp(own_secs[o].after, mt_sections[t].id)) SEC_ADD(own_secs[o].id, own_secs[o].title, own_secs[o].parent);
    }
    int n_game_secs = nsecs;
    /* the extension's own sections after the game's (ext_sections), their parents by id */
    const ext_section *es = NULL;
    int nes = ext_sections(&es);
    for (int e = 0; e < nes && nsecs < OB_GAME_SECTIONS_MAX; e++) {
        secs[nsecs] = (ob_game_section){ es[e].title, es[e].parent ? SEC_FIND(es[e].parent) : -1, es[e].help };
        ids[nsecs++] = es[e].id;
    }
    if (nes > OB_GAME_SECTIONS_MAX - n_game_secs) fprintf(stderr, "Game page: %d of the extension's %d sections shown\n", OB_GAME_SECTIONS_MAX - n_game_secs, nes);
    /* a row's section: its mod's, else the layout's */
    #define ROW_SEC(row_, id_) ({ const char *s_ = (id_); \
        for (int q_ = 0; cd_opts[row_].key && q_ < N_ROW_MODS; q_++) { \
            if (strcmp(row_mods[q_].key, cd_opts[row_].key)) continue; \
            for (int t_ = 0; t_ < MT_MODS; t_++) if (!strcmp(mt_mods[t_].name, row_mods[q_].mod)) s_ = mt_mods[t_].section; \
            break; \
        } \
        SEC_FIND(s_); })
    /* an extension's group (ext.h EXT_GROUP_...): the section its rows go to when they follow no row of the game's */
    static const char *const group_sec_id[EXT_GROUPS] = { "rosters", "gameplay", "referee", "rink", "scoreboard", "sound", "segacd", "developer" };
    static const struct { int row, group; const char *sec; } layout[] = {
        { CD_ROSTERS, 0, "rosters" }, { CD_ROSTERMENU, 0, "rosters" }, { CD_ICECREST, 0, "rosters" }, { CD_SEASON, 0, "rosters" },
        { CD_FAKESHOT, 1, "moves" }, { CD_FAKESHOT + 1, 1, "moves" }, { CD_SHOTBLOCK, 1, "moves" },
        { CD_LINES, 1, "lines" }, { CD_EXTRABTN, 1, "lines" }, { CD_BTNICONS, 1, "lines" },
        { CD_FIGHT, 1, "fighting" }, { CD_FIGHTRATE, 1, "fighting" }, { CD_FIX0 + FIX_INSTIGATOR, 1, "fighting" },
        { CD_CPU, 1, "computer" },
        { CD_DIFFICULTY, 1, "computer" },
        { CD_DIFFICULTY + 4, 1, "df-custom" },   /* (Custom scaling: Blended / Flat) */
        { CD_DF_CUSTOM0 + 0, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 1, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 2, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 3, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 4, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 5, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 6, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 7, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 8, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 9, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 10, 1, "df-custom" },
        { CD_DF_CUSTOM0 + 11, 1, "df-custom" },
        { CD_DIFFICULTY + 1, 1, "df-custom" }, { CD_DF_AUTO, 1, "df-custom" }, { CD_DIFFICULTY + 3, 1, "df-custom" },   /* (Catch-up, Auto level,
                                                  * Referee leans: on the Custom difficulty page, as on the ROM's Difficulty page; Abdul 2026-12-14) */
        { CD_DF_RATE0 + 0, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 1, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 2, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 3, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 4, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 5, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 6, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 7, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 8, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 9, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 10, 1, "df-rates-cpu" },
        { CD_DF_RATE0 + 11, 1, "df-rates-your" },
        { CD_DF_RATE0 + 12, 1, "df-rates-your" },
        { CD_DF_RATE0 + 13, 1, "df-rates-your" },
        { CD_DF_RATE0 + 14, 1, "df-rates-your" },
        { CD_DF_RATE0 + 15, 1, "df-rates-your" },
        { CD_DF_RATE0 + 16, 1, "df-rates-your" },
        { CD_DF_RATE0 + 17, 1, "df-rates-your" },
        { CD_DF_RATE0 + 18, 1, "df-rates-your" },
        { CD_DF_RATE0 + 19, 1, "df-rates-your" },
        { CD_DF_RATE0 + 20, 1, "df-rates-your" },
        { CD_DF_RATE0 + 21, 1, "df-rates-your" },
        { CD_WEIGHT, 1, "cartbugs" }, { CD_FADEHOLD, 1, "fixes" }, { CD_MATCHUPSYNC, 1, "fixes" },
        { CD_NOSE, 1, "nose4web" },
        { CD_FIX0 + FIX_COMEBACK, 1, "n4w-scoring" }, { CD_FIX0 + FIX_ASSIST2, 1, "n4w-scoring" }, { CD_FIX0 + FIX_REGAINASSIST, 1, "n4w-scoring" },
        { CD_FIX0 + FIX_ONETIMERASSIST, 1, "n4w-scoring" }, { CD_FIX0 + FIX_STICKSHOTS, 1, "n4w-scoring" },
        { CD_FIX0 + FIX_AGGRESSION, 1, "n4w-checking" }, { CD_FIX0 + FIX_BCHECK, 1, "n4w-checking" }, { CD_FIX0 + FIX_REPEATCHECK, 1, "n4w-checking" },
        { CD_FIX0 + FIX_PSTABLE, 1, "n4w-penalties" }, { CD_FIX0 + FIX_PENALTYSHOT, 1, "n4w-penalties" }, { CD_FIX0 + FIX_BENCHHOP, 1, "n4w-penalties" },
        { CD_FIX0 + FIX_SHORTHANDED, 1, "n4w-penalties" },
        { CD_FIX0 + FIX_AWARENESS, 1, "n4w-skating" }, { CD_FIX0 + FIX_ROCKETPASS, 1, "n4w-skating" }, { CD_FIX0 + FIX_RUNAWAY, 1, "n4w-skating" },
        { CD_FIX0 + FIX_POWERPLAY, 1, "n4w-teams" },
        { CD_FIX0 + FIX_ORGAN, 1, "n4w-sound" },
        { CD_FIX0 + FIX_FODOTS, 1, "n4w-league" }, { CD_FIX0 + FIX_HYBRIDICING, 1, "n4w-league" },
        { CD_FIX0 + FIX_GREENFAN, 1, "n4w-looks" },
        { CD_FIX0 + FIX_NOICING, 1, "n4w-league" }, { CD_FIX0 + FIX_OFFLINESC1, 1, "n4w-lines" },
        { CD_FIX0 + FIX_SNIPING, 1, "n4w-scoring" }, { CD_FIX0 + FIX_SHOTSCATTER, 1, "n4w-scoring" },
        { CD_FIX0 + FIX_GOALIETURN, 1, "n4w-goalies" }, { CD_FIX0 + FIX_GOALIEBLADE, 1, "n4w-goalies" }, { CD_FIX0 + FIX_BLINDRING, 1, "n4w-goalies" },
        { CD_FIX0 + FIX_CENTREDEF, 1, "n4w-skating" }, { CD_FIX0 + FIX_CROWD, 1, "n4w-skating" },
        { CD_N4WVAL + 0, 1, "n4w-goalies" }, { CD_N4WVAL + 1, 1, "n4w-goalies" }, { CD_N4WVAL + 2, 1, "n4w-goalies" },
        { CD_N4WVAL + 3, 1, "n4w-goalies" }, { CD_N4WVAL + 4, 1, "n4w-goalies" },
        { CD_N4WVAL + 5, 1, "n4w-skating" }, { CD_N4WVAL + 6, 1, "n4w-skating" }, { CD_N4WVAL + 7, 1, "n4w-skating" },
        { CD_N4WVAL + 8, 1, "n4w-skating" }, { CD_N4WVAL + 9, 1, "n4w-skating" },
        { CD_N4WVAL + 10, 1, "n4w-penalties" }, { CD_N4WVAL + 11, 1, "n4w-lines" }, { CD_N4WVAL + 12, 1, "n4w-teams" },
        { CD_N4WVAL + 13, 1, "n4w-goalies" }, { CD_N4WVAL + 14, 1, "n4w-skating" }, { CD_N4WVAL + 15, 1, "n4w-skating" },
        { CD_N4WVAL + 16, 1, "n4w-skating" }, { CD_N4WVAL + 17, 1, "n4w-teams" },
        { CD_N4WVAL + 18, 1, "n4w-penalties" }, { CD_N4WVAL + 19, 1, "n4w-penalties" }, { CD_N4WVAL + 20, 1, "n4w-lines" },
        { CD_N4WVAL + 21, 1, "n4w-skating" }, { CD_N4WVAL + 22, 1, "n4w-skating" }, { CD_N4WVAL + 23, 1, "n4w-checking" },
        { CD_N4WVAL + 24, 1, "n4w-lines" }, { CD_N4WVAL + 25, 1, "n4w-skating" }, { CD_N4WVAL + 26, 1, "n4w-skating" },
        { CD_N4WVAL + 27, 1, "n4w-league" },
        { CD_N4WVAL + 28, 1, "fighting" }, { CD_N4WVAL + 29, 1, "fighting" }, { CD_N4WVAL + 30, 1, "fighting" },
        { CD_N4WVAL + 31, 1, "fighting" }, { CD_N4WVAL + 32, 1, "fighting" }, { CD_N4WVAL + 33, 1, "fighting" },
        { CD_N4WVAL + 34, 1, "n4w-penalties" }, { CD_N4WVAL + 35, 1, "n4w-scoring" },
        { CD_N4WVAL + 36, 1, "n4w-league" }, { CD_N4WVAL + 37, 1, "n4w-league" },
        { CD_WHITEICE, 3, "rink-ice" }, { CD_RINKLINES, 3, "rink-ice" }, { CD_ARENAS, 3, "rink-ice" }, { CD_BENCHFLOOR, 3, "rink-ice" },
        { CD_PCSPRITES, 3, "rink-players" }, { CD_BENCHSTAFF, 3, "rink-players" }, { CD_FACEOFFPC, 3, "rink-players" }, { CD_SKINTONES, 3, "rink-players" }, { CD_FOFACES, 3, "rink-players" }, { CD_PCPHOTOS, 3, "rink-players" },
        { CD_WIDESCREEN, 3, "rink-screen" }, { CD_SMOOTHFADE, 3, "rink-screen" },
        { CD_TICKER, 4, "scoreboard" }, { CD_SCORE92, 4, "scoreboard" }, { CD_SB92COLOUR, 4, "scoreboard" }, { CD_PENNAME, 4, "scoreboard" }, { CD_BOX, 4, "scoreboard" },
        { CD_MUSIC, 5, "sound-music" }, { CD_ORGAN, 5, "sound-music" },
        { CD_SFX, 5, "sound-effects" }, { CD_SFXALL, 5, "sound-effects" },
        { CD_CROWD, 5, "sound-crowd" }, { CD_CROWD_CARTVOL, 5, "sound-crowd" }, { CD_CROWD_CD, 5, "sound-crowd" }, { CD_CROWD_CDVOL, 5, "sound-crowd" },
        { CD_VOICE, 5, "sound-voice" },
        /* (the Sega CD's rules: cd_rows' first) */
        { 0, 6, "segacd-play" }, { 1, 6, "segacd-play" }, { 2, 6, "segacd-play" }, { 8, 6, "segacd-play" },
        { 5, 6, "segacd-look" }, { CD_SCREENS, 6, "segacd-look" }, { CD_TITLE, 6, "segacd-look" }, { CD_PHOTOS, 6, "segacd-look" },
        { CD_CAREER, 6, "segacd-look" },
        { 6, 6, "segacd-sound" }, { 7, 6, "segacd-sound" },
        { CD_INTRO, 6, "segacd-movie" }, { CD_DEDITHER, 6, "segacd-movie" }, { CD_SMOOTH, 6, "segacd-movie" }, { CD_COLOUR, 6, "segacd-movie" },
        { CD_SPLIT, 6, "segacd-movie" }, { CD_MOVIELOOK, 6, "segacd-movie" },
        { 3, 6, "segacd-fixes" }, { 4, 6, "segacd-fixes" },
        { CD_FIGHTCHEAT, 7, "developer" }, { CD_DEBUGPER, 7, "developer" },
    };
    static int order[CD_OPTS + EXT_ROWS_MAX];
    int norder = 0;
    char placed[EXT_ROWS_MAX] = { 0 };
    for (int g = 0; g < EXT_GROUPS; g++) {                /* (a group's rows, an extension's after the row it names ("": the group's first); then its others at the group's end) */
        for (int k = -1; k < (int)(sizeof layout / sizeof layout[0]); k++) {
            int first = norder;
            if (k < 0) {                                  /* (an extension's rows that come first) */
                for (int x = 0; x < ext_n; x++)
                    if (!placed[x] && ext_r[x].group == g && ext_r[x].after && !*ext_r[x].after) { order[norder++] = CD_OPTS + x; placed[x] = 1; cd_opts[CD_OPTS + x].group = SEC_FIND(group_sec_id[g]); }
            } else {
                if (layout[k].group != g) continue;
                cd_opts[layout[k].row].group = ROW_SEC(layout[k].row, layout[k].sec);
                order[norder++] = layout[k].row;
            }
            for (int at = first; at < norder; at++)       /* (the row, then each row that names it: an extension's may name another's; it joins that row's section) */
                for (int x = 0; x < ext_n; x++)
                    if (!placed[x] && ext_r[x].group == g && ext_r[x].after && cd_opts[order[at]].key && !strcmp(ext_r[x].after, cd_opts[order[at]].key)) {
                        order[norder++] = CD_OPTS + x;
                        placed[x] = 1;
                        cd_opts[CD_OPTS + x].group = cd_opts[order[at]].group;
                    }
        }
        for (int x = 0; x < ext_n; x++)
            if (!placed[x] && ext_r[x].group == g) { order[norder++] = CD_OPTS + x; placed[x] = 1; cd_opts[CD_OPTS + x].group = SEC_FIND(group_sec_id[g]); }
    }
    for (int x = 0; x < ext_n; x++) if (!placed[x]) { order[norder++] = CD_OPTS + x; cd_opts[CD_OPTS + x].group = -1; }   /* (a group past the page's: on the first page) */
    for (int x = 0; x < ext_n; x++) {                     /* (a row that names its section: there, in the order above) */
        int f = ext_r[x].section ? SEC_FIND(ext_r[x].section) : -1;
        if (f >= 0) cd_opts[CD_OPTS + x].group = f;
        else if (ext_r[x].section) fprintf(stderr, "Game page: row %s names an unknown section %s\n", ext_r[x].key, ext_r[x].section);
    }
    /* a ROM mod that is three rows or more here (its settings, each a row): a page of its own in its section, titled as the
     * ROM's menu titles it, so no page holds more than the ROM's (nine) */
    for (int t = 0; t < MT_MODS && nsecs < OB_GAME_SECTIONS_MAX; t++) {
        int n = 0, sec = -1;
        for (int q = 0; q < N_ROW_MODS; q++)
            if (!strcmp(row_mods[q].mod, mt_mods[t].name))
                for (int rr = 0; rr < CD_OPTS; rr++) if (cd_opts[rr].key && !strcmp(cd_opts[rr].key, row_mods[q].key)) { n++; sec = cd_opts[rr].group; }
        if (n < 3) continue;
        for (int q = 0; q < N_ROW_MODS; q++)
            if (!strcmp(row_mods[q].mod, mt_mods[t].name))
                for (int rr = 0; rr < CD_OPTS; rr++) if (cd_opts[rr].key && !strcmp(cd_opts[rr].key, row_mods[q].key)) cd_opts[rr].group = nsecs;
        secs[nsecs] = (ob_game_section){ mt_mods[t].title, sec, NULL };
        ids[nsecs++] = mt_mods[t].name;
    }
    {   int dl = SEC_FIND("difficulty");                  /* (the difficulty ladder's Custom pages: inside its own page) */
        for (int t = 0; dl >= 0 && t < nsecs; t++) if (!strncmp(ids[t], "df-", 3)) secs[t].parent = dl;
        int dc = SEC_FIND("df-custom");                   /* (Catch-up, Auto level, Referee leans: on the Custom difficulty page, though */
        for (int q = 1; dc >= 0 && q <= 4; q++) cd_opts[CD_DIFFICULTY + q].group = dc;   /* (the difficulty mod's, as on the ROM) */
    }
    #undef SEC_FIND
    #undef SEC_ADD
    #undef ROW_SEC
    #undef N_ROW_MODS
    ob_game_set_order(order, norder);
    ob_game_set_sections(secs, nsecs);
    if (getenv("NHL94_GAME_TREE")) {                     /* (a test's look at the tree: each section, then its rows) */
        for (int t = 0; t < nsecs; t++) {
            int d = 0; for (int u = secs[t].parent; u >= 0; u = secs[u].parent) d++;
            fprintf(stderr, "%*s[%s] %s\n", 2 * d, "", ids[t], secs[t].title);
            for (int k = 0; k < norder; k++) {
                const ob_game_opt *o = &cd_opts[order[k]];
                if (o->group != t || !o->label) continue;
                fprintf(stderr, "%*s  %s (%s)", 2 * d, "", o->label, o->key);
                if (getenv("NHL94_GAME_TREE")[0] == 'p') {   /* (NHL94_GAME_TREE=presets: each preset's choice, Cartridge | Sega CD | Recommended) */
                    const signed char *pp[3] = { pv[0], pv[1], pv[2] };
                    fprintf(stderr, " =");
                    for (int q = 0; q < 3; q++) { int v = pp[q][order[k]]; fprintf(stderr, "%s%s", q ? " | " : " ", o->choices && v >= 0 && v < o->nchoices ? o->choices[v] : "?"); }
                }
                fprintf(stderr, "\n");
            }
        }
    }
    page_cartridge = pv[0];
    ob_game_set_counted(page_counted);
    ob_game_ops ops = { NULL, cd_opts, CD_OPTS + ext_n, cd_changed, NULL, presets, 3 };
    page_setting_up = 1;
    ob_game_set_ops(&host, &ops);
    page_setting_up = 0;
    fixes_from_rows();                                    /* (the league rules at start: the set's format.ini, as it may have changed since) */
    ob_box_set_show(ob_game_get(&host, CD_BOX));          /* (the row's value at start, an ini's or its default: before ob_box_init) */
}

static void shell_controllers(void) { controls_window(); }   /* (the window menu's Input > Controllers: the Controls window, as the overlay's; Overbar's pad setup only where it can't open) */
static void shell_sides(void) { ob_pads_sides_open(); }

/* ---- the select-sides screen in the cartridge's own art: its EA SPORTS pattern (ScoutMap) for the field, the title in the big font
 * (BigFontMap), the black box from the frame (FramerMap), each team's setup-screen banner, and the small font (SmallFontMap, the credits' look)
 * for the rest ---- */
struct gfont { uint32_t *pic; int w, h; int x[96], adv[96], ink[96]; int row_h; };   /* x: the glyph's left in the picture, ink: its width */
static struct gfont big_f, small_f;
static uint32_t *frame_pic;
static int fw_, fh_, sides_art_tried;
static int sides_team[2];
static SDL_atomic_t sides_teams_new;               /* (game_starting) the teams were set again: their banners drawn again (another roster set, the same numbers) */

static void font_measure(struct gfont *f, int cell_w, int cell_h, int first_row)
{
    if (cell_w == 16) {                                       /* the big font: glyphs are cut where a column is empty (the cells are not all alike) */
        int seg[48][2], n = 0, start = -1;
        for (int x = 0; x <= f->w && n < 40; x++) {
            int ink = 0;
            for (int y = 0; x < f->w && y < f->h && !ink; y++) ink = f->pic[(size_t)y * f->w + x] >> 24;
            if (ink && start < 0) start = x;
            if (!ink && start >= 0) {
                if (x - start >= 28) { seg[n][0] = start; seg[n++][1] = 15; seg[n][0] = start + 15; seg[n++][1] = x - start - 15; }   /* two joined glyphs */
                else { seg[n][0] = start; seg[n++][1] = x - start; }
                start = -1;
            }
        }
        for (int c = 0; c < 96; c++) { f->x[c] = 0; f->ink[c] = 0; f->adv[c] = 8; }
        for (int c = 0; c < 36 && c < n; c++) { f->x[c] = seg[c][0]; f->ink[c] = seg[c][1]; f->adv[c] = seg[c][1] + 1; }
        return;
    }
    for (int c = 0; c < 96; c++) {
        int cx = c % 32 * 8, cy = (first_row + c / 32) * 8, lo = cell_w, hi = -1;
        f->x[c] = cx; f->ink[c] = 0; f->adv[c] = 8;
        for (int x = 0; x < cell_w; x++)
            for (int y = 0; y < cell_h; y++)
                if (f->pic[(size_t)(cy + y) * f->w + cx + x] >> 24) { if (x < lo) lo = x; if (x > hi) hi = x; }
        if (hi >= lo) { f->x[c] = cx; f->ink[c] = 8; f->adv[c] = 8; }     /* (the small font is eight wide each, as on the game's screens) */
        f->x[c] |= cy << 16;                                  /* (the row in the high bits) */
    }
}

static void sides_art(void)
{
    if (sides_art_tried) return;
    sides_art_tried = 1;
    big_f.pic = rosters_picture("BigFontMap", &big_f.w, &big_f.h, 1);
    small_f.pic = rosters_picture("SmallFontMap", &small_f.w, &small_f.h, 1);
    frame_pic = rosters_picture("FramerMap", &fw_, &fh_, 1);
    if (big_f.pic) font_measure(&big_f, 16, 16, 0);
    if (small_f.pic) font_measure(&small_f, 8, 8, 1);
}

static int glyph_index(const struct gfont *f, int big, unsigned char ch)
{
    if (big) { if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 32); return ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= '0' && ch <= '9' ? 26 + ch - '0' : -1; }
    (void)f;
    return ch >= 32 && ch < 128 ? ch - 32 : -1;
}

static int sides_text_width(void *ud, const char *s, int big)
{
    const struct gfont *f = big ? &big_f : &small_f;
    int w = 0;
    (void)ud;
    sides_art();
    if (!f->pic) return (int)strlen(s) * 6;
    for (; *s; s++) { int i = glyph_index(f, big, (unsigned char)*s); w += i < 0 ? (big ? 15 : 8) : f->adv[i]; }
    return big && w > 0 ? w - 1 : w;
}

static void sides_text(void *ud, uint32_t *px, int w, int h, int pitch, int x, int y, const char *s, uint32_t argb, int big, int scale)
{
    const struct gfont *f = big ? &big_f : &small_f;
    int gh = big ? 16 : 8, pass;
    (void)ud;
    sides_art();
    if (!f->pic) return;
    for (pass = 1; pass < 2; pass++) {            /* (the small font: a black shadow first, then the letters) */
        int pen = 0;
        for (const char *p = s; *p; p++) {
            int i = glyph_index(f, big, (unsigned char)*p);
            if (i < 0) { pen += big ? 15 : 8; continue; }
            int gx = f->x[i] & 0xFFFF, gy = f->x[i] >> 16;
            for (int j = 0; j < gh; j++)
                for (int k = 0; k < f->ink[i]; k++) {
                    uint32_t c = f->pic[(size_t)(gy + j) * f->w + gx + k];
                    if (!(c >> 24)) continue;
                    if (!big) {
                        int shade = (c >> 16 & 0xFF) < 250;
                        c = pass == 0 || shade ? 0xFF000000u : argb;     /* (the font's second tone is its dark edge) */
                    }
                    int dx = (x + pen + k + (pass == 0 && !big)) * scale, dy = (y + j + (pass == 0 && !big)) * scale;
                    for (int v = 0; v < scale; v++)
                        for (int u = 0; u < scale; u++)
                            if (dx + u < w && dy + v < h) px[(size_t)(dy + v) * pitch + dx + u] = c;
                }
            pen += f->adv[i];
        }
    }
}

static void sides_frame(void *ud, uint32_t *px, int w, int h, int pitch, int x, int y, int bw, int bh, int scale)
{
    (void)ud;
    sides_art();
    for (int j = 0; j < bh; j++)
        for (int i = 0; i < bw; i++) {
            int gx = i / scale, gy = j / scale, gw = bw / scale, gh = bh / scale, sx, sy;
            if (x + i < 0 || x + i >= w || y + j < 0 || y + j >= h) continue;
            sx = gx < 8 ? gx : gx >= gw - 8 ? 24 - (gw - gx) : 8 + (gx - 8) % 8;
            sy = gy < 8 ? gy : gy >= gh - 8 ? 24 - (gh - gy) : 8 + (gy - 8) % 8;
            if (!frame_pic) px[(size_t)(y + j) * pitch + x + i] = 0xFF000000u;
            else if (sx >= 0 && sx < fw_ && sy >= 0 && sy < fh_ && frame_pic[sy * fw_ + sx] >> 24) px[(size_t)(y + j) * pitch + x + i] = frame_pic[sy * fw_ + sx];
        }
}

static void sides_team_plate(void *ud, uint32_t *px, int w, int h, int pitch, int x, int y, int team, int scale)
{
    static uint32_t banner[2][88 * 16];
    static int have[2] = { -2, -2 }, ok[2];
    (void)ud;
    if (SDL_AtomicSet(&sides_teams_new, 0)) have[0] = have[1] = -2;
    if (have[team] != sides_team[team]) { have[team] = sides_team[team]; ok[team] = rosters_banner(have[team], banner[team]) == 0; }
    /* the art under the game's own bevel: a light edge top and left, grey, dark at the bottom and right (as on the game's screen) */
    for (int j = 0; j < 16 * scale; j++)
        for (int i = 0; i < 88 * scale; i++) {
            int gx = i / scale, gy = j / scale;
            uint32_t v = ok[team] ? banner[team][gy * 88 + gx] : 0xFF000000u;
            if (x + i < 0 || x + i >= w || y + j < 0 || y + j >= h) continue;
            if (gy == 0) v = 0xFFDBDBDBu;
            else if (gx == 0) { if (gy == 15) continue; v = 0xFFDBDBDBu; }
            else if (gy == 15) v = 0xFF242424u;
            else if (gx == 87) v = 0xFF242424u;
            else if (gx == 1 || gy == 1) v = 0xFF929292u;
            else if (gx == 86 || gy == 14) v = 0xFF494949u;
            px[(size_t)(y + j) * pitch + x + i] = v;
        }
}

static void sides_background(void *ud, uint32_t *px, int w, int h, int pitch)
{
    static uint32_t *pic;
    static int pw, ph, tried;
    (void)ud;
    if (!tried) { tried = 1; pic = rosters_picture("ScoutMap", &pw, &ph, 0); }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) px[(size_t)y * pitch + x] = pic ? pic[(y % ph) * pw + x % pw] : 0xFF0000B2u;
}
static SDL_atomic_t sides_state;                   /* 0 none, 1 asked for by the game, 2 open */

/* ---- the select-sides screen's jerseys: an extension's choices of them (native/ext.h ext_jerseys), none here ---- */
static const char *jersey_names[2][OB_SIDES_MAX_JERSEYS];
static int pcs_jersey_offer(int team, int away) { return native_net_on() ? 0 : pcs_jerseys(team, away, jersey_names[away], OB_SIDES_MAX_JERSEYS); }   /* (the PC player sprites row's: the ROM's selector) */
static int jerseys_of(int team, int away)
{
    int n = pcs_jersey_offer(team, away);
    return n > 1 ? n : ext_jerseys(team, away, jersey_names[away], OB_SIDES_MAX_JERSEYS);
}
/* the choice made on the screen: the PC player sprites row's when it offered them, else the extension's */
static void jerseys_picked(int side, int team, int k)
{
    if (team >= 0 && pcs_jersey_offer(team, side) > 1) { pcs_jersey_picked(side, team, k); ext_jerseys_picked(side, team, 0); return; }
    pcs_jersey_picked(side, -1, 0);
    ext_jerseys_picked(side, team, k);
}
static uint32_t gpgx_rgb(uint16_t c) { return mdrt_vdp_rgb(c, MDRT_RGB_GPGX); }

/* The playoffs: the screen seats the devices as they were last game, by side. When they all sat on one side, they move to the side of the
 * user's playoff team in this game (Abdul 2026-12-14: Pittsburgh away, the next series it was home and the pad stayed away), as NHL 96
 * Genesis's SetContTeams starts pad 1 on it; two players on both sides stay where they were. side: 0 away (column 0), 1 home, -1 none */
static volatile int sides_user_side = -1;
static void sides_follow_playoff_team(ob_sides *s, int side)
{
    int col = -1;
    if (side < 0 || !s) return;
    for (int i = 0; i < s->n; i++) {
        if (s->d[i].team < 0) continue;
        if (col >= 0 && col != s->d[i].team) return;
        col = s->d[i].team;
    }
    if (col < 0 || col == side) return;
    for (int i = 0; i < s->n; i++) if (s->d[i].team == col) s->d[i].team = (int8_t)side;
    s->changes++;
}

static volatile int seat_n, seat_pad[4];              /* the select-sides screen's seating: game pad j reads player seat_pad[j] (seat_n: none, no remap) */

/* (the game's thread, as a new game begins: lockstep.c) the select-sides screen first; the game waits for it. Not in a session, where the room
 * decides, and not with sides.at_start=0 in settings.ini. */
static void game_starting(void)
{
    seat_n = 0;
    if (native_net_on() || !F.o || SDL_AtomicGet(&F.quit) || !atoi(pads_get("sides.at_start", "1"))) return;
    sides_team[0] = native_game_teams[0];
    sides_team[1] = native_game_teams[1];
    sides_user_side = native_game_user_side;
    SDL_AtomicSet(&sides_teams_new, 1);
    jerseys_picked(0, -1, 0);                             /* (a new screen: none picked yet) */
    jerseys_picked(1, -1, 0);
    SDL_AtomicSet(&sides_state, 1);
    while (SDL_AtomicGet(&sides_state) && !SDL_AtomicGet(&F.quit)) native_idle_frame();   /* (the main menu's song plays on behind it) */
    {   int team[4], n = 0;                            /* who plays what: game pad j is the j-th player with a device (visitors play team 2, home team 1) */
        for (int p = 0; p < 4 && p < MDRT_PADS; p++)
            if (ob_pads_seated(p)) { seat_pad[n] = p; team[n] = (p & 1) ? 1 : 2; n++; }
        seat_n = native_apply_seats(team, n) ? n : 0;
    }
}
/* the select-sides screen's skater in each team's chosen jersey (Abdul 2026-11-29): NHL 95 PC's with the Game page's PC sprites on,
 * else the anthem skater backported from the PC to Genesis colours (sides_anthem.h), else the cartridge's anthem frame SIDES_FRAME, from the cartridge's sprite pieces (video94.asm's addframe2) in the jersey's 16 colours */
#define SIDES_FRAME 21                                  /* (the anthem's: SPAglide facing the viewer, as an extension's lines them up) */
static unsigned be16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
#include "sides_anthem.h"
/* the anthem skater backported from NHL 95 PC (sides_anthem.h) in the jersey's 16 colours, centred, his feet on the bottom row */
static int anthem_skater(const uint16_t c[16], uint32_t *out, int ow, int oh)
{
    if (SIDES_ANTHEM_W > ow || SIDES_ANTHEM_H > oh) return -1;
    memset(out, 0, sizeof(uint32_t) * (size_t)ow * (size_t)oh);
    int bx = (ow - SIDES_ANTHEM_W) / 2, by = oh - SIDES_ANTHEM_H;
    for (int y = 0; y < SIDES_ANTHEM_H; y++)
        for (int x = 0; x < SIDES_ANTHEM_W; x++) {
            char ch = sides_anthem[y][x];
            int v = ch <= '9' ? ch - '0' : ch - 'a' + 10;
            if (v) out[(by + y) * ow + bx + x] = 0xFF000000u | mdrt_vdp_rgb(c[v], MDRT_RGB_GPGX);
        }
    return 0;
}
static int cart_skater(const uint16_t c[16], uint32_t *out, int ow, int oh)
{
    const uint8_t *tab = rom_ptr(ART(Sprites) + be32(rom_ptr(ART(Sprites)) + 4));
    unsigned idx = SIDES_FRAME * 2u;
    if (idx + 2 >= (unsigned)be16(tab + 2)) return -1;
    int n = (be16(tab + idx + 2) - be16(tab + idx)) >> 3, x0 = 1 << 14, y0 = 1 << 14, x1 = -x0, y1 = -y0;
    const uint8_t *pc = tab + be16(tab + idx);
    for (int i = 0; i < n; i++) {
        const uint8_t *q = pc + 8 * i;
        int xx = (int16_t)be16(q), yy = (int16_t)be16(q + 2), tw = ((q[7] >> 2) & 3) + 1, th = (q[7] & 3) + 1;
        if (xx < x0) x0 = xx;
        if (yy < y0) y0 = yy;
        if (xx + tw * 8 > x1) x1 = xx + tw * 8;
        if (yy + th * 8 > y1) y1 = yy + th * 8;
    }
    if (n <= 0 || x1 - x0 > ow || y1 - y0 > oh) return -1;
    memset(out, 0, sizeof(uint32_t) * (size_t)ow * (size_t)oh);
    int bx = (ow - (x1 - x0)) / 2 - x0, by = oh - y1;              /* (centred, his feet on the bottom) */
    for (int i = n - 1; i >= 0; i--) {                             /* (the first piece on top) */
        const uint8_t *q = pc + 8 * i;
        int xx = (int16_t)be16(q), yy = (int16_t)be16(q + 2), tile = be16(q + 4), at = be16(q + 6), tw = ((q[7] >> 2) & 3) + 1, th = (q[7] & 3) + 1;
        for (int ty = 0; ty < th * 8; ty++)
            for (int tx = 0; tx < tw * 8; tx++) {
                int sx = at & 0x0800 ? tw * 8 - 1 - tx : tx, sy = at & 0x1000 ? th * 8 - 1 - ty : ty;
                const uint8_t *t = rom_ptr(ART(Spritetiles) + ((uint32_t)(tile + (sx >> 3) * th + (sy >> 3)) << 5));
                int v = t[(sy & 7) * 4 + ((sx & 7) >> 1)];
                v = sx & 1 ? v & 15 : v >> 4;
                if (!v) continue;
                int X = bx + xx + tx, Y = by + yy + ty;
                if (X >= 0 && Y >= 0 && X < ow && Y < oh) out[Y * ow + X] = 0xFF000000u | mdrt_vdp_rgb(c[v], MDRT_RGB_GPGX);
            }
    }
    return 0;
}
static void sides_jersey(void *ud, uint32_t *px, int w, int h, int pitch, int x, int y, int bw, int bh, int t, int k, int scale)
{
    int team = sides_team[t & 1], away = !(t & 1), sw = bw / scale, sh = bh / scale;
    static uint32_t pic[64 * 64];
    if (team < 0 || team >= ROSTERS_MAX || sw > 64 || sh > 64) return;
    uint16_t c[16];
    memcpy(c, rosters_team((uint16_t)team)->colours[away], 16 * sizeof c[0]);   /* (its usual jersey, or an extension's choice k) */
    if (pcs_jersey_offer(team, away) > 1) {               /* (the PC player sprites row: NHL 95 PC's anthem skater in the template's colours) */
        if (pcs_jersey_skater(team, away, k, pic, sw, sh, gpgx_rgb) < 0) return;
    } else {
        int which = ext_jersey(team, away, k, c);
        if (ext_skater(team, which, away, pic, sw, sh) < 0 && anthem_skater(c, pic, sw, sh) < 0 && cart_skater(c, pic, sw, sh) < 0) return;
    }
    for (int j = 0; j < sh * scale; j++)
        for (int i = 0; i < sw * scale; i++) {
            uint32_t v = pic[(j / scale) * sw + i / scale];
            int X = x + i, Y = y + j;
            if ((v >> 24) && X >= 0 && Y >= 0 && X < w && Y < h) px[(size_t)Y * pitch + X] = v;
        }
}
static const ob_sides_skin sides_skin = { .background = sides_background, .text = sides_text, .text_width = sides_text_width, .frame = sides_frame,
                                        .team = sides_team_plate, .team_w = 88, .team_h = 16, .jersey = sides_jersey };

/* --sides-shot FILE (headless): the select-sides screen in the game's own art, as the window shows it with two devices seated and one ready,
 * each team's jerseys to choose (an extension's, if it has any) and the home team's second chosen */
int frontend_sides_shot(const char *path)
{
    static ob_sides sd;
    static uint32_t pic[960 * 672];
    ob_sides_game g;
    memset(&g, 0, sizeof g);
    g.skin = sides_skin;
    g.teams = 2; g.seats = 2; g.per_team = 2;
    g.team_name[0] = "Away"; g.team_name[1] = "Home";
    sides_team[0] = 10; sides_team[1] = 11;
    const char *pick = getenv("SIDES_SHOT_TEAMS");             /* (a test: "away,home" teams, then how many times the home team's jersey moves on) */
    int down = 1;
    if (pick) sscanf(pick, "%d,%d,%d", &sides_team[0], &sides_team[1], &down);
    SDL_AtomicSet(&sides_teams_new, 1);
    ob_sides_init(&sd, &g, 0, NULL, NULL);
    ob_sides_open(&sd);
    ob_sides_add(&sd, 0, "Keyboard");
    ob_sides_add(&sd, 1, "Gamepad 1");
    ob_sides_input(&sd, 0, MDRT_MENU_LEFT);
    ob_sides_input(&sd, 1, MDRT_MENU_RIGHT);
    for (int t = 0; t < 2; t++) { int n = jerseys_of(sides_team[t], !t); if (n > 1) ob_sides_set_jerseys(&sd, t, jersey_names[!t], n); }   /* (an extension's jersey choices, if any) */
    for (int i = 0; i < down; i++) ob_sides_input(&sd, 1, MDRT_MENU_DOWN);   /* (the home team's next jersey) */
    ob_sides_input(&sd, 0, MDRT_MENU_OK);
    ob_sides_draw(&sd, pic, 960, 672, 960);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n960 672\n255\n");
    for (int i = 0; i < 960 * 672; i++) { unsigned char c[3] = { (unsigned char)(pic[i] >> 16), (unsigned char)(pic[i] >> 8), (unsigned char)pic[i] }; fwrite(c, 1, 3, f); }
    fclose(f);
    return 0;
}

int mdrt_sdl_run(mdrt_config *cfg, const mdrt_sdl_options *o, mdrt_game_fn game, void *user)
{
    ob_profile profile = OB_PROFILE_DESKTOP;
    char why[600];
    memset(&F, 0, sizeof F);
    F.o = o; F.cfg = cfg; F.game = game; F.user = user;
    if (!ob_plat_init(&profile)) return 1;
    F.lock = SDL_CreateMutex();
    settings_load();
    int tree_only = getenv("NHL94_GAME_TREE") && !find_rom(why, sizeof why);   /* (the tree and its presets need no cartridge: CI's check) */
    if (!tree_only && !find_rom(why, sizeof why)) {
        char msg[1400];
        snprintf(msg, sizeof msg, "No NHL '94 cartridge found: %s.\n\nPut your NHL '94 Genesis ROM beside the program (any name; .gen, .md, .bin or .smd).",
                 why[0] ? why : o->rom_hint ? o->rom_hint : "");
        fprintf(stderr, "%s\n", msg);
        if (profile != OB_PROFILE_HANDHELD) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NHL '94", msg, NULL);
        return 1;
    }
    pads_cfg = (ob_pads_cfg){ .players = MDRT_PADS, .n = BUTTONS, .b = buttons, .start = 7, .src_w = 320, .src_h = 224,
                              .get = pads_get, .set = pads_set, .save = settings_write,
                              .team_name = { "Away", "Home" }, .skin = &sides_skin };
    controls_mouse(&controls, pads_cfg.mouse_btn);        /* (the mouse: left B, right C, middle A, unless the Controls window changed them) */
    ob_pads_init(&pads_cfg);
    F.adaptor = ob_pads_extra() ? MDRT_ADAPTOR_EA4WAY : MDRT_ADAPTOR_NONE;
    settings_prune();
    options_from_settings();
    settings_write();
    ob_host_init(&host, OB_PORT_GENESIS, profile);
#ifndef NHL94_EXTENSION
    host.blend_ok = 1;                                /* Video > Blend (a TV's blur): this port's own build only, not an extension's (Abdul 2026-12-07) */
#endif
    ob_host_load_ini_beside(&host, "overbar.ini");   /* the Overbar settings stay set between runs */
    rules_widescreen(host.widescreen);
    game_page_init();                                 /* (after overbar.ini: its game_ lines are kept until the rows are known) */
    if (tree_only) return 0;                          /* (NHL94_GAME_TREE with no cartridge: the dump alone, tools/mods_presets.py) */
    {
        extern const bx_scene BOX_GEN94;              /* box_gen94.c: the box on the first launch (experimental) */
        ob_box_init(&host, &BOX_GEN94);
    }
    {
        ob_online_ops ops;
        memset(&ops, 0, sizeof ops);
        ops.max_pads = MDRT_PADS;                     /* (up to four players: 4 Way Play) */
        ops.max_delay = 10;
        ops.roles = 3;
        ops.start = online_start;
        ops.leave = online_leave;
        ops.status = online_status;
        ops.lan_address = ob_net_lan_address;
        ob_online_set_ops(&host, &ops);
    }
    {
        ob_shell shell;
        memset(&shell, 0, sizeof shell);
        shell.controllers = shell_controllers;
        shell.sides = shell_sides;
        host.sides_menu = 1;
        ob_shell_set(&shell);
    }
    {
        ob_plat_hooks hooks = { .title = o->title ? o->title : "NHL '94", .win_w = (host.widescreen ? 400 : 320) * (o->scale > 0 ? o->scale : 3), .win_h = 224 * (o->scale > 0 ? o->scale : 3),
                                .cls = OB_CLASS_LORES, .src_w = 320, .src_h = 224, .frame = hook_frame, .wide = hook_wide, .changed = hook_changed,
                                .action = hook_action, .captures = hook_captures, .raw_key = hook_raw_key, .raw_button = hook_raw_button,
                                .draw_over = hook_draw_over, .quit = hook_quit, .modal = hook_modal, .esc_opens = 1, .event = hook_event,
                                .game_name = "NHL 94", .game_platform = "For Sega Genesis" };
        host.widescreen_ok = 1;                       /* (the Widescreen setting: wide.c) */
        if (!ob_plat_open(&hooks, &host)) return 1;
    }
    {
        SDL_AudioSpec want = { .freq = cfg->audio_rate ? (int)cfg->audio_rate : 48000, .format = AUDIO_S16SYS, .channels = 2, .samples = 512 }, got;
        F.dev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
        if (!F.dev) fprintf(stderr, "no sound (%s): the frames keep time by the clock\n", SDL_GetError());
        F.rate = F.dev ? (unsigned)got.freq : (unsigned)want.freq;
        cfg->audio_rate = F.rate;
    }
    cfg->platform = (mdrt_platform){ .user = NULL, .present = present, .audio = audio, .wait = frame_wait, .input = input, .idle = idle };
    if (!start_game()) { fprintf(stderr, "the game could not start\n"); return 1; }
    native_game_start_hook = game_starting;
    rm_init((rm_bits){ .a = MDRT_PAD_A, .b = MDRT_PAD_B, .c = MDRT_PAD_C, .start = MDRT_PAD_START });
    native_replay_pass_hook = replaycam_pass;          /* (the game's thread; never online: replaycam.c) */
    { extern uint8_t scout_b_back; scout_b_back = 1; }    /* (the scouting report: C or Right the next matchup, B or Left the one before) */
    test_aid_arm();
    while (!SDL_AtomicGet(&F.quit)) {
        test_aid_tick();
        link_tick();
        if (native_net_window_poll()) restart_console(1);
        {   int v = SDL_AtomicSet(&roster_menu_req, 0);   /* (the setup menu's Rosters line: as the Game page's row, then straight back to the menu) */
            if (v > 0 && !F.session) { ob_game_set(&host, CD_ROSTERS, v - 1); cd_changed(NULL, CD_ROSTERS, v - 1); if (cd_restart) menuopts_setup_fast(1); }
        }
        if (cd_restart) { cd_restart = 0; if (!F.session) restart_console(0); else menuopts_setup_fast(0); }   /* (the Game page's roster set) */
        menuopts_rosters_line(rosters_menu_on && !native_net_on() && !F.session, rosters_menu_word, rosters_menu_change);
        menuopts_link_line(ext_link_line() && !native_net_on() && !F.session, ext_link_word, ext_link_change);
        ob_plat_pump();
        ob_pads_tick();
        if (SDL_AtomicSet(&screen_changed, 0)) ob_pads_mouse_fresh();
        { extern uint8_t setup_no_players; setup_no_players = (uint8_t)(!native_net_on() && !F.session && atoi(pads_get("sides.at_start", "1")));   /* (controller setup says who plays: no Players line) */
#ifndef NHL94_VANILLA
          extern uint8_t setup_mode_lines; setup_mode_lines = (uint8_t)(!native_net_on() && !F.session);
#endif
        }   /* (the lines a mode does not use left out, as NHL 95 Genesis: always in the window, Abdul 2026-12-06; never in a session, whose menus are the host's) */
        if (SDL_AtomicGet(&sides_state) == 1) {
            ob_pads_sides_open();
            sides_follow_playoff_team(ob_pads_sides(), sides_user_side);
            for (int t = 0; t < 2; t++) {                     /* (each column's team: the visitors on the left, setplayercolors' away) */
                int n = jerseys_of(sides_team[t], !t);
                if (n > 1) ob_sides_set_jerseys(ob_pads_sides(), t, jersey_names[!t], n);
            }
            SDL_AtomicSet(&sides_state, 2);
        } else if (SDL_AtomicGet(&sides_state) == 2 && !ob_pads_sides_active()) {
            for (int t = 0; t < 2; t++)                       /* (the jerseys chosen, for setplayercolors) */
                jerseys_picked(!t, sides_team[t], jerseys_of(sides_team[t], !t) > 1 ? ob_sides_jersey(ob_pads_sides(), t) : 0);
            SDL_AtomicSet(&sides_state, 0);
        }
        {   /* the select-sides screen opened in the middle of a game (Input, Select sides): its seating then too, as a new game's (Abdul: the mouse
             * added as the away side did nothing) */
            static int mid;
            int up = ob_pads_sides_active() && !SDL_AtomicGet(&sides_state);
            if (up) mid = 1;
            else if (mid && !ob_pads_sides_active()) {
                mid = 0;
                if (!native_net_on() && !F.session && native_play_frames) {
                    int team[4], n = 0;
                    for (int p = 0; p < 4 && p < MDRT_PADS; p++)
                        if (ob_pads_seated(p)) { seat_pad[n] = p; team[n] = (p & 1) ? 1 : 2; n++; }
                    if (n) { native_seats_later(team, n); seat_n = n; }
                }
            }
        }
        int in_play = 0;
        static int ca[8][4], ca_n, ca_w;                 /* an extension's buttons for the mouse (native/ext.h ext_click_areas) */
        static uint32_t ca_press[8], ca_back;
        ca_w = 320; ca_back = 0;
        ca_n = native_in_replay() ? 0 : ext_click_areas(ca, ca_press, 8, &ca_w, &ca_back);
        if (ca_n < 0 || ca_n > 8) ca_n = 0;
        {   /* the mouse steers in play (the game's frames are running) and steps through the menus otherwise */
            static unsigned seen_frames;
            static Uint32 play_ms;
            if (native_play_frames != seen_frames) { seen_frames = native_play_frames; play_ms = SDL_GetTicks(); }
            in_play = play_ms && SDL_GetTicks() - play_ms < 250u;
            ob_pads_mouse_mode(play_ms && SDL_GetTicks() - play_ms < 250u);
            /* (the instant replay runs inside the pause menu, but the pause menu's rows are not on the screen: no pointer at them. The mouse
             * has gestures of its own there (replaymouse.h: hook_event), Overbar's mouse pad quiet) */
            {   static unsigned seen_menu; static Uint32 menu_ms;       /* a game menu is being read: the mouse points at its rows */
                static ob_menu_rect mr[OB_MENU_ROWS]; int rect[OB_MENU_ROWS][4], n, sel, lr;
                ob_pad_menu pm = { mr, 0, 0, 0, MDRT_PAD_C, MDRT_PAD_B, 320, 0, 0, 0 };
                if (native_menu_calls != seen_menu) { seen_menu = native_menu_calls; menu_ms = SDL_GetTicks(); }
                if (!ca_n && !native_in_replay() && ((menu_ms && SDL_GetTicks() - menu_ms < 250u) || native_menu_waiting()) && !(play_ms && SDL_GetTicks() - play_ms < 250u) && native_menu_rows(rect, OB_MENU_ROWS, &n, &sel, &lr)) {
                    for (int i = 0; i < n; i++) { mr[i].x = rect[i][0] + (F.width > 320 ? (F.width - 320) / 2 : 0); mr[i].y = rect[i][1]; mr[i].w = rect[i][2]; mr[i].h = rect[i][3]; }
                    pm.n = n; pm.sel = sel; pm.lr = lr; pm.grid = native_menu_kind() == 3; pm.rleft = native_menu_kind() == 2;   /* (the setup screen: a right click steps an option back) */ if (native_menu_kind() >= 3) pm.back = MDRT_PAD_START;     /* the line editor and the playoff tree: right click is Start */ pm.w = F.width > 0 ? F.width : 320;
                    ob_pads_menu(&pm);
                } else ob_pads_menu(NULL);
            }
            {   int ax, ay, mp = ob_pads_mouse_player();
                if (seat_n) { int jj = -1; for (int q = 0; q < seat_n; q++) if (seat_pad[q] == mp) jj = q; mp = jj; }
                if (mp >= 0 && native_player_on_screen(mp, &ax, &ay)) ob_pads_mouse_anchor(ax, ay);
                else ob_pads_mouse_anchor(0, 0);
            }
        }
        int opening = segacd_opening();
        ob_pads_mouse_steps(!opening && !ca_n);                        /* (moving the mouse is not a press on the logos and the title) */
        {   /* (the clicks that leave the opening screens are not the menu's: the mouse presses nothing till a second after, its button up and
             * the clicking stopped a moment) */
            static Uint32 quiet_ms; static int held, was, quiet;
            Uint32 now = SDL_GetTicks();
            int ldown = (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0;
            if (opening) { quiet_ms = now + 1000; held = ldown; }
            else if (!ldown) held = 0;
            if (quiet && ldown && !was && quiet_ms - now < 700u) quiet_ms = now + 700;   /* (still clicking: not yet) */
            was = ldown;
            quiet = opening || held || (Sint32)(quiet_ms - now) > 0;
            {   static int was_replay;                    /* the instant replay: the mouse's own gestures (replaymouse.h) */
                int r = native_in_replay();
                if (r != was_replay) { rm_reset(); was_replay = r; }
                if (r) {
                    rm_tick(now, native_replay_banner());
                    SDL_AtomicSet(&rm_pad_at, (F.session || native_net_on()) ? 0 : native_replay_pad());   /* (online: this machine's first pad) */
                }
                test_mouse_tick();
                ob_pads_mouse_quiet(quiet || r || ca_n);
            }
        }
        for (int p = 0; p < MDRT_PADS; p++) {
            int src = seat_n ? (p < seat_n ? seat_pad[p] : -1) : p;       /* (after the select-sides screen the pads are the seated players') */
            SDL_AtomicSet(&F.buttons[p], src >= 0 ? (int)menu_faces(src, pad_word(ob_pads_read(src))) : 0);
        }
        {   static uint32_t was[4];                       /* (Button icons' Auto: the kind of the pad last pressed; player 1's till one is) */
            static int pressed;
            for (int p = 0; p < 4 && p < MDRT_PADS; p++) {
                if (!ob_pads_seated(p) || p == ob_pads_mouse_player()) continue;
                uint32_t b = ob_pads_read(p);
                if (b & ~was[p]) { btnicons_pad(btnicons_pad_kind(ob_pads_controller(p))); pressed = 1; }
                was[p] = b;
            }
            if (!pressed) btnicons_pad(btnicons_pad_kind(ob_pads_controller(0)));
        }
        if (!in_play) {      /* in the menus any seated device (the keyboard too) drives the game's first pad, wherever the seating put it */
            int any = 0;
            for (int p = 0; p < 4 && p < MDRT_PADS; p++) if (ob_pads_seated(p) && p != ob_pads_mouse_player()) any |= (int)menu_faces(p, (uint16_t)(ob_pads_read(p) & 0xFFF));
            SDL_AtomicSet(&F.buttons[0], SDL_AtomicGet(&F.buttons[0]) & 0xFFF);   /* (no extra button in the menus) */
            SDL_AtomicSet(&F.buttons[0], SDL_AtomicGet(&F.buttons[0]) | any);
        }
        {   /* a left click on the logos, the title and the license page leaves them, as a press of Start does (the movie takes its own) */
            static int was_down;
            static Uint32 click_until;
            int down = (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0;
            if (down && !was_down && opening && !host.overlay_open && !ob_screen_up()) click_until = SDL_GetTicks() + 60;
            was_down = down;
            if (click_until && SDL_GetTicks() < click_until) SDL_AtomicSet(&F.buttons[0], SDL_AtomicGet(&F.buttons[0]) | MDRT_PAD_START);
            else click_until = 0;
        }
        {   /* an extension's buttons (ext_click_areas): a left click on one presses its buttons, a right click its back, a moment each */
            static int was_l, was_r;
            static Uint32 ca_until;
            static uint32_t ca_bits;
            int mx = 0, my = 0;
            Uint32 st = SDL_GetMouseState(&mx, &my), now = SDL_GetTicks();
            int l = (st & SDL_BUTTON_LMASK) != 0, rb = (st & SDL_BUTTON_RMASK) != 0, hit = -1;
            if (ca_n && pic_dst.w > 0 && pic_dst.h > 0 && !host.overlay_open && !ob_screen_up()) {
                long px = (long)(mx - pic_dst.x) * ca_w / pic_dst.w, py = (long)(my - pic_dst.y) * 224 / pic_dst.h;
                for (int i = 0; i < ca_n; i++)
                    if (px >= ca[i][0] && px < ca[i][0] + ca[i][2] && py >= ca[i][1] && py < ca[i][1] + ca[i][3]) { hit = i; break; }
                if (l && !was_l && hit >= 0) { ca_bits = ca_press[hit]; ca_until = now + 70; }
                if (rb && !was_r && ca_back) { ca_bits = ca_back; ca_until = now + 70; }
            }
            ob_pointer_hand_set(3, hit >= 0);
            was_l = l; was_r = rb;
            if (ca_until && (Sint32)(ca_until - now) > 0) SDL_AtomicSet(&F.buttons[0], SDL_AtomicGet(&F.buttons[0]) | (int)ca_bits);
            else ca_until = 0;
        }
        segacd_movie_pause(hold_state && !(segacd_movie_playing() && !hold_other));
        ext_intro_pause(hold_state && !(ext_intro_playing() && !hold_other));   /* (the movie is a full-window screen itself: only something over it pauses it) */
        intro_tick();
        segacd_career_tick(F.dev, F.rate, SDL_AtomicGet(&cd_dedither));
        cd_no_disc();
        pc_no_files();
        season_no_rom();
        for (int k = 0; k < ext_n; k++) cd_opts[CD_OPTS + k].label = ext_r[k].label;   /* (an extension's labels: one may say a file was not found) */
        for (int k = 0; k < more_n; k++) if (more_idx[k] >= 0 && more_r[k].label) cd_opts[more_idx[k]].label = more_r[k].label;   /* (and its label on a row of the game's it gives more choices) */
        hold_other = ob_pads_setup_active() || (ob_pads_sides_active() && !SDL_AtomicGet(&sides_state)) || host.overlay_open;   /* (the sides screen a new game asked for: the game waits on it itself, its song playing on) */
        hold_state = hold_other || ob_screen_up() || bar_hold;
        ob_plat_present();
        ob_plat_frame_done(SDL_AtomicSet(&F.fresh, 0));
        if (SDL_AtomicGet(&F.done)) break;
        SDL_Delay(2);
    }
    shutdown_game();
    ob_plat_close();
    SDL_Quit();
    return 0;
}

const char *mdrt_sdl_home(const char *app) { (void)app; return NULL; }
