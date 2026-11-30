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
#include "mdrt/platform_sdl2.h"
#include "mdrt/settings.h"
#include "mdrt/vdp.h"
#include "overbar/plat.h"
#include "overbar/box.h"
#include "overbar/plat_pads.h"
#include "overbar/net.h"
#include "native.h"
#include "replaymouse.h"
#include "optionsui.h"
#include "rules.h"
#include "overbar/postfx.h"
#include "overbar/screen.h"
#include "segacd.h"
#include "sfxall.h"
#include "announcer.h"
#include "voiceclips.h"
#include "classicjersey.h"
#include "pcsfx.h"
#include "debugcodes.h"
#include "pcsong.h"
#include "pccrowd.h"
#include "fightrate.h"
#include "whiteice.h"
#include "benchfloor.h"
#include "hats.h"
#include "pcspr.h"
#include "rom.h"
#include "pcled.h"
#include "cardcolor.h"
#include "logocolor.h"
#include "pcstars.h"
#include "wide.h"
#include "overbar/sides.h"
#include "mdrt/menu.h"

#define SETTINGS "settings.ini"


#define SQUEUE 3                                      /* frames of sound queued before the game is let go on */

enum { BUTTONS = 12 };
static const ob_pad_button buttons[BUTTONS] = {
    { "up", MDRT_PAD_UP, "Up", "I", "", NULL },       { "down", MDRT_PAD_DOWN, "Down", "K", "", NULL },
    { "left", MDRT_PAD_LEFT, "Left", "J", "", NULL }, { "right", MDRT_PAD_RIGHT, "Right", "L", "", NULL },
    { "a", MDRT_PAD_A, "Z", "Q", "x", "A" },          { "b", MDRT_PAD_B, "X", "W", "a", "B" },
    { "c", MDRT_PAD_C, "C", "E", "b", "C" },          { "start", MDRT_PAD_START, "Return", "Tab", "start", "pause" },
    { "x", MDRT_PAD_X, "", "", "leftshoulder", "X" }, { "y", MDRT_PAD_Y, "", "", "y", "Y" },
    { "z", MDRT_PAD_Z, "", "", "rightshoulder", "Z" }, { "mode", MDRT_PAD_MODE, "", "", "", "Mode" },
};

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
    int width, height, wide;                          /* wide: the picture is a widescreen one (wide.h) */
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
            "# player 3 or 4 has keys or a controller at power on.\n";
        mdrt_settings_parse(F.set, head, sizeof head - 1);
    }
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
static SDL_atomic_t screen_changed;                   /* (present) the picture's width changed: ob_pads_mouse_fresh in the window's loop */
static void present(void *user, const uint16_t *px, int w, int h, int pitch)
{
    (void)user;
    static uint32_t pic[320 * 240];
    if (w > 320) w = 320;
    if (h > 240) h = 240;
    const mdrt_vdp *vdp = mdrt_get_vdp(F.m);
    if (host.widescreen) {                                /* (16:9: the overlay windows keep their 4:3 gaps, wide.c) */
        static uint16_t moved[320 * 240];
        int from, to;
        const mdrt_vdp *mv = wide_windows(vdp, &from, &to);
        if (mv != vdp) {
            for (int y = 0; y < h; y++) memcpy(moved + y * 320, px + (long)y * pitch, (size_t)w * 2);
            if (from < to) mdrt_vdp_render_lines(mv, moved, 320, from, to);
            vdp = mv; px = moved; pitch = 320;
        }
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) pic[y * 320 + x] = 0xFF000000u | mdrt_vdp_rgb(px[y * pitch + x], MDRT_RGB_GPGX);
    if (w <= 320 && h <= 240) pclayers_present(vdp, px, pitch, pic, w, h, 320);   /* (NHL 95 PC's skater sprites and white ice, when on) */
    if (w <= 320 && h <= 240) logocolor_present(vdp, pic, w, h, 320);   /* (the roster set's logos and centre ice in full colour: under the PC's skaters, which it reads from pclayers, and the hats) */
    if (w <= 320 && h <= 240) hats_present(pic, w, h, 320);                      /* (the SNES's hat trick hats, when on) */
    if (w <= 320 && h <= 240) cardcolor_present(vdp, pic, w, h, 320);   /* (the players' photos in colour, when on) */
    if (w <= 320 && h <= 240) pcstars_present(pic, w, h, 320);          /* (NHL 95 PC's three stars' text overlay, while they run) */
    int cd = w <= 320 && h <= 224 && segacd_present(pic, w, h);   /* (the Sega CD's opening screens, when they are on) */
    if (cd) { w = 320; h = 224; }
    SDL_LockMutex(F.lock);
    F.wide = host.widescreen;
    rules_widescreen(host.widescreen);           /* (the wide rink from the next power on: rules.c) */
    if (F.wide) w = wide_frame(vdp, pic, w, h, 320, F.picture, WIDE_MAX_W, cd);   /* (the sides: wide.c) */
    else if (!cd && native_net_on() && (wide_rink_frame(w) || wide_hor_frame(w))) wide_crop_follow(), w = wide_crop(mdrt_get_vdp(F.m), pic, h, 320, F.picture, WIDE_MAX_W);   /* (a 16:9 player's wide rink, here 4:3) */
    else for (int y = 0; y < h; y++) memcpy(F.picture + y * WIDE_MAX_W, pic + y * 320, (size_t)w * 4);
    {   /* a new picture width (the 320-wide screens and the 256-wide ones, or the wide rink's: the window's shape changes): the old picture
         * fades out first, then black while the game's own picture is still fading out (no flash of it back), then the new one fades in,
         * so the shape never changes under a picture that is showing */
        enum { FADE = 15, STEADY = 6 };
        static uint32_t last[WIDE_MAX_W * 240];
        static int last_w, last_h, out, in, dark, still;
        static long prev;
        if (last_w && (w != last_w) && !out && !dark && !native_net_on()) {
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
    static int16_t mixed[2 * 4096];
    if (frames > 0 && frames <= 4096) {                 /* (the Sega CD disc's music and crowd, when they play) */
        memcpy(mixed, samples, (size_t)frames * 4);
        segacd_mix(mixed, frames, F.rate);
        sfxall_mix(mixed, frames, F.rate);
        announcer_mix(mixed, frames, F.rate);
        pcsfx_mix(mixed, frames, F.rate);
        pcsong_mix(mixed, frames, F.rate);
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
    F.thread = SDL_CreateThread(game_thread, "game", NULL);
    if (!F.thread) { mdrt_free(F.m); F.m = NULL; }
    return F.thread != NULL;
}

/* ---- the window ---- */

static void wide_rows_sync(void);
static void ref_row_sync(void);
static void anthem_rule_sync(int row_changed);
static void siren_rule_sync(int row_changed);
static const uint32_t *hook_frame(int *w, int *h)
{
    wide_rows_sync();
    ref_row_sync();
    anthem_rule_sync(0);
    siren_rule_sync(0);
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
static void hook_wide(int *num, int *den) { if (F.wide) { *num = 5; *den = 4; } }
static int hook_captures(void) { return ob_pads_setup_active() || ob_pads_sides_active() || options_ui_active(); }
static void hook_raw_key(int sc) { if (options_ui_active()) options_ui_key(sc); else ob_pads_setup_key(sc); }
static void hook_raw_button(int slot, int b) { if (options_ui_active()) options_ui_button(slot, b); else ob_pads_setup_button(slot, b); }
static int hook_action(int id) { if (id == OB_ID_CONTROLLERS) ob_pads_setup_open(-1); return 1; }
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
    int hl = native_in_highlight() && ob_pads_mouse_playing();
    if (hl) ob_pads_mouse_mode(0);
    ob_pads_mouse_draw(dst);
    if (hl) ob_pads_mouse_mode(1);
}
static void hook_draw_over(const SDL_Rect *dst) { pic_dst = *dst; ob_pads_setup_draw(dst); mouse_draw(dst); options_ui_draw(dst); }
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
static const char *const cd_off_on[2] = { "off", "on" };
static const char *game_help[128];              /* the Game page's description lines (ob_game_set_help) */
static const struct { int rule; const char *key; int group; } cd_rows[] = {
    { RULE_CD_SKATING, "cd_skating", 1 }, { RULE_CD_CORNERS, "cd_corners", 1 }, { RULE_CD_PSBOX, "cd_penalty_shot_box", 1 },
    { RULE_CD_PASSWORD, "cd_password", 1 }, { RULE_CD_CLEARSHOT, "cd_clear_shots", 1 }, { RULE_CD_COLOURS, "cd_colours", 1 },
    { RULE_CD_SOUNDS, "cd_sounds", 1 }, { RULE_CD_SONGS, "cd_songs", 1 }, { RULE_CD_PERIOD_END, "cd_period_end", 1 },
    { RULE_HOLD, "hold_play", 4 },
    { RULE_FIGHT, "fighting", 4 },                       /* (NHL 93's fighting) */
    { RULE_FIGHT_RATINGS, "fight_ratings", 4 },          /* (the fighters' ratings from NHLPA 93 and NHL 96 PC) */
    { RULE_ANNOUNCE, "announce_timing", 4 },             /* (when the rink announcer speaks, and play waits for it) */
    { RULE_PENALTIES, "double_minors", 4 },              /* (NHL 96 Genesis's double minors) */
    { RULE_FAKESHOT, "fake_shot", 4 },                   /* (NHL 95's moves, PC or Genesis style each: mods/moves.c) */
    { RULE_DROPPASS, "drop_pass", 4 },
    { RULE_SHOTBLOCK, "shot_block", 4 },
    { RULE_GOALIE, "goalie_anims", 4 },                  /* (the goalie's saves by another game's rules, and the PC hop: mods/goalie.c) */
    { RULE_TICKER_HL, "ticker_highlights", 4 },          /* (the other games' highlights from the pregame: mods/ticker.c) */
    { RULE_PENCALL, "penalty_call", 4 },                 /* (NHL 95 PC's penalty call by the referee in play: mods/referee.c) */
    { RULE_PCTIMING, "pc_timing", 4 },                   /* (NHL 95 PC's timing of the cartridge's animations: mods/anims.c) */
    { RULE_FACEOFF, "faceoffs", 4 },                     /* (NHL 95 PC's face off: mods/faceoff.c) */
    { RULE_STARS, "three_stars", 4 },                    /* (NHL 95 PC's three stars on the ice after the game: mods/stars.c) */
    { RULE_PASSING, "passing", 4 },                      /* (NHL 95 PC's passing: mods/pass.c) */
    { RULE_ONETIMER, "one_timers", 4 },                  /* (NHL 95 PC's one-timer: mods/pass.c) */
    { RULE_BENCHFALL, "bench_fall", 4 },                 /* (NHL 95 PC's bench fall: mods/benchfall.c) */
    { RULE_CUP, "cup_celebration", 4 },                  /* (NHL 95 PC's Stanley Cup presentation: mods/cup.c) */
    { RULE_PCLINES, "pc_lines", 4 },                     /* (NHL 95 PC's lines: four forward lines, three pairs: mods/pclines.c) */
    { RULE_CELEBRATE, "celebration_puck", 4 },           /* (NHL 95 PC's assscore: a celebrating skater leaves the puck: mods/cup.c) */
    { RULE_SKIP, "skip_between_plays", 4 },              /* (NHL 95 PC's skip between plays, B or C: mods/hold.c) */
};
#define CD_ROWS ((int)(sizeof cd_rows / sizeof cd_rows[0]))
#define CD_HOLD 9                                          /* (RULE_HOLD) */
#define CD_FIGHT 10                                        /* (RULE_FIGHT) */
#define CD_FIGHTRATE 11                                    /* (RULE_FIGHT_RATINGS) */
#define CD_ANNOUNCE 12                                     /* (RULE_ANNOUNCE) */
#define CD_PENALTIES 13                                    /* (RULE_PENALTIES) */
#define CD_FAKESHOT 14                                     /* (RULE_FAKESHOT, then RULE_DROPPASS, RULE_SHOTBLOCK, RULE_GOALIE) */
#define CD_GOALIE 17
#define CD_TICKER 18                                       /* (RULE_TICKER_HL) */
#define CD_PENCALL 19                                      /* (RULE_PENCALL) */
#define CD_PCTIMING 20                                     /* (RULE_PCTIMING) */
#define CD_FACEOFF 21                                      /* (RULE_FACEOFF) */
#define CD_STARS 22                                        /* (RULE_STARS) */
#define CD_PASSING 23                                      /* (RULE_PASSING) */
#define CD_ONETIMER 24                                     /* (RULE_ONETIMER) */
#define CD_BENCHFALL 25                                    /* (RULE_BENCHFALL) */
#define CD_CUP 26                                          /* (RULE_CUP) */
#define CD_PCLINES 27                                      /* (RULE_PCLINES) */
#define CD_CELEBRATE 28                                    /* (RULE_CELEBRATE) */
#define CD_SKIP 29                                         /* (RULE_SKIP) */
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
#define CD_ANNOUNCER (CD_ROWS + 15)                        /* (NHL 95 PC's rink announcer, its own files: group 4) */
#define CD_PCPHOTOS (CD_ROWS + 14)                        /* (the cartridge's photos in colour, from the player's PC files: cardcolor.c) */
#define CD_WHITEICE (CD_ROWS + 16)                         /* (white ice: group 4) */
#define CD_HATS (CD_ROWS + 17)                            /* (NHL 94 SNES's hat trick hats, its own ROM: group 4) */
#define CD_WIDESCREEN (CD_ROWS + 18)                      /* (the picture 4:3 or 16:9: Overbar's host.widescreen, also on its Scaling page) */
#define CD_PCSPR (CD_ROWS + 19)                            /* (NHL 95 PC's skater sprites, its own files: group 4) */
#define CD_PCSIREN (CD_ROWS + 20)                          /* (NHL 95 PC's goal siren, its own file: group 4) */
#define CD_PCHORN (CD_ROWS + 21)                           /* (and its end of period horn) */
#define CD_PCREF (CD_ROWS + 22)                            /* (a referee on the ice, from NHL 95 PC's frames: group 4) */
#define CD_PCLOGO (CD_ROWS + 23)                           /* (NHL 95 PC's centre ice logos, its own files: group 4) */
#define CD_PCANTHEM (CD_ROWS + 24)                         /* (NHL 95 PC's national anthems, its own files: group 4) */
#define CD_CROWD_CARTVOL (CD_ROWS + 25)                    /* (the three crowd beds: CD_CROWD is the cartridge's, then each bed's volume) */
#define CD_CROWD_CD (CD_ROWS + 26)
#define CD_CROWD_CDVOL (CD_ROWS + 27)
#define CD_CROWD_PC (CD_ROWS + 28)
#define CD_CROWD_PCVOL (CD_ROWS + 29)
#define CD_SPLIT (CD_ROWS + 30)                          /* (the movie's 50/50 demo: the disc's own left, the enhanced right) */
#define CD_PCREFPHYS (CD_ROWS + 31)                        /* (the referee and the skaters, as NHL 95 PC's: off, the picture's alone (visual), or in play (RULE_REFEREE)) */
#define CD_FIGHTCHEAT (CD_ROWS + 32)                      /* (debug: typing FIGHT makes the next check a fight; offline only) */
#define CD_ROSTERMENU (CD_ROWS + 33)                      /* (a Rosters line on the game's own setup menu: setup_rosters_line) */
#define CD_CROWD_REACT (CD_ROWS + 34)                     /* (the crowd's reactions: the cartridge's or NHL 95 PC's: pccrowd.c) */
#define CD_SFXALL (CD_ROWS + 35)                          /* (the Sound limit: the cartridge driver's 5 FM + 1 PCM channels and 8 track slots, or all sounds: sfxall.c) */
#define CD_ALTJERSEY (CD_ROWS + 36)                       /* (alternate jerseys picked on the select-sides screen: jersey_colours) */
#define CD_PCBOARD (CD_ROWS + 37)                         /* (NHL 95 PC's LED message board, its own files: group 4, pcled.c) */
#define CD_PCCLOCK (CD_ROWS + 38)                         /* (its scoreboard's clock and score) */
#define CD_PCPOPUP (CD_ROWS + 39)                         /* (its call banners: OFFSIDE, ICING ...) */
#define CD_OLYMPICS (CD_ROWS + 40)                        /* (the setup menu's New Tournament: the Olympic one, olympics.c) */
#define CD_MUSIC_TIMING (CD_ROWS + 41)                    /* (when an in-game organ cue plays: the cartridge's moments or NHL 95 PC's: pcsong.c) */
#define CD_BENCHFLOOR (CD_ROWS + 42)                      /* (NHL 95 PC's grey bench and box floors: group 4, benchfloor.c) */
#define CD_PCSFX (CD_ROWS + 43)                           /* (NHL 95 PC's sound effects in place of the cartridge's, its own files: pcsfx.c) */
#define CD_PCSCORE (CD_ROWS + 44)                         /* (the score box: the LED one's two lines or one, or NHL 92's crests over the scores: pcled.c) */
#define CD_FULLLOGOS (CD_ROWS + 45)                       /* (a roster set's logos and centre ice in full colour: logocolor.c) */
#define CD_VOICECLIPS (CD_ROWS + 46)                      /* (the new voice clips, mods/voice-clips: voiceclips.c; each role follows its retail voice's row) */
#define CD_ICETEXT (CD_ROWS + 47)                         /* (with Realistic centre ice: the arena's name round it, art/ice/text) */
#define CD_ICELINE (CD_ROWS + 48)                         /* (with Realistic centre ice: the season's centre red line, art/ice/line) */
#define CD_DEBUGPER (CD_ROWS + 49)                       /* (debug: the period 5 or 30 seconds long; offline only: debugcodes.c) */
#define CD_ORGAN (CD_ROWS + 50)                          /* (the rink organ's source: the cartridge's FM songs, the Sega CD's tracks, NHL 95 PC's cues: pcsong.c) */
#define CD_CLASSICJERSEY (CD_ROWS + 51)                  /* (Abdul's edits to the classic sets' jerseys, rosters/jerseyfixes-classic.txt: classicjersey.c) */
#define CD_OPTS (CD_ROWS + 52)
#define CROWD_VOLS 40                                     /* (the crowd volumes: 5% to 200% in steps of 5%) */
#define CROWD_VOL_100 19                                  /* (the choice for 100%) */
static int crowd_vol_of(int idx) { int v = ob_game_get(&host, idx); return 5 * ((v < 0 ? 0 : v >= CROWD_VOLS ? CROWD_VOLS - 1 : v) + 1); }
static void crowd_apply(void)
{
    segacd_set_crowd((ob_game_get(&host, CD_CROWD) ? 1 : 0) | (ob_game_get(&host, CD_CROWD_CD) ? 2 : 0));
    segacd_set_crowd_vol(crowd_vol_of(CD_CROWD_CARTVOL), crowd_vol_of(CD_CROWD_CDVOL));
    pcsfx_set_crowd(ob_game_get(&host, CD_CROWD_PC) != 0);
    pcsong_set_organ(ob_game_get(&host, CD_ORGAN));                    /* (the rink organ: its own row, not the PC crowd's, Abdul 2026-11-30) */
    pcsfx_set_crowd_vol(crowd_vol_of(CD_CROWD_PCVOL));
    pccrowd_set_reactions(ob_game_get(&host, CD_CROWD_REACT) != 0);
    pcsong_set_music_timing(ob_game_get(&host, CD_MUSIC_TIMING) != 0);
}
static ob_game_opt cd_opts[CD_OPTS];
static int page_setting_up;                               /* (1 while ob_game_set_ops tells cd_changed each row's first value) */
static const char *const cd_logo_pc[4] = { "Cartridge", "NHL 95 PC", "NHL 94 PC", "Realistic" };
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
/* debug: FIGHT typed on the keyboard arms the next check to start a fight (native_fight_cheat_take, mods/fight.c's checkfight).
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
static void jersey_colours(uint16_t team, int away, uint16_t c[16]);
static SDL_atomic_t alt_jerseys;                          /* the Game page's "Alternate jerseys": the select-sides screen offers each team's */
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

static void rule_from_row(const char *bare, int rule, int value);
static void cd_changed(void *ctx, int index, int value)
{
    (void)ctx;
    if (index == CD_MUSIC) { segacd_set_music(value); return; }
    if (index == CD_CROWD || index == CD_CROWD_CARTVOL || index == CD_CROWD_CD || index == CD_CROWD_CDVOL || index == CD_CROWD_PC || index == CD_CROWD_PCVOL || index == CD_CROWD_REACT || index == CD_MUSIC_TIMING || index == CD_ORGAN) { crowd_apply(); return; }
    if (index == CD_VOICE) { segacd_set_voice(value); return; }
    if (index == CD_SCREENS) { segacd_set_screens(value); return; }
    if (index == CD_TITLE) { segacd_set_title(value); return; }
    if (index == CD_INTRO) { segacd_set_intro(value); return; }
    if (index == CD_DEDITHER) { SDL_AtomicSet(&cd_dedither, value); return; }
    if (index == CD_SMOOTH) { SDL_AtomicSet(&cd_smooth, value); return; }
    if (index == CD_COLOUR) { SDL_AtomicSet(&cd_colour, value); return; }
    if (index == CD_SPLIT) { SDL_AtomicSet(&cd_split, value); return; }
    if (index == CD_MOVIELOOK) { host.movie_own = value != 0; return; }   /* (hook_frame keeps the two rows alike) */
    if (index == CD_PHOTOS) { segacd_set_photos(value); return; }
    if (index == CD_CAREER) { segacd_set_career(value, ending); return; }
    if (index == CD_PCPHOTOS) { cardcolor_set(value); return; }
    if (index == CD_ALTJERSEY) { SDL_AtomicSet(&alt_jerseys, value); return; }
    if (index == CD_FULLLOGOS) { logocolor_set(value); return; }
    if (index == CD_ICETEXT) { logocolor_ice_text(value); return; }
    if (index == CD_ICELINE) { logocolor_ice_line(value); return; }
    if (index == CD_OLYMPICS) { olympics_set(value); return; }
    if (index == CD_SFX) {                                /* (one row: the cartridge's, the Sega CD disc's or NHL 95 PC's; pc_sfx kept alike for the ini) */
        segacd_set_sfx(value == 1);
        if (page_setting_up && value != 2 && ob_game_get(&host, CD_PCSFX)) return;   /* (an older ini's PC row on: CD_PCSFX's turn moves it here) */
        pcsfx_set_sfx(value == 2);
        ob_game_set(&host, CD_PCSFX, value == 2);
        return;
    }
    if (index == CD_SFXALL) { sfxall_set(value); return; }
    if (index == CD_ANNOUNCER) {                          /* (turned on by the player while the timing says "talks over the face off": the PC's, right
                                                           * after the goal. Not when the page is set up: the row is on by default, the timing off) */
        announcer_set(value);
        if (value && !page_setting_up && ob_game_get(&host, CD_ANNOUNCE) == 0) {
            ob_game_set(&host, CD_ANNOUNCE, 1);
            rule_from_row("announce_timing", RULE_ANNOUNCE, 1);
        }
        return;
    }
    if (index == CD_VOICECLIPS) { voiceclips_set(value); return; }
    if (index == CD_CLASSICJERSEY) { classicjersey_set(value); return; }
    if (index == CD_PCSIREN) { pcsfx_set_goal(value); siren_rule_sync(1); return; }
    if (index == CD_PCHORN) { pcsfx_set_horn(value); return; }
    if (index == CD_PCSFX) {                              /* (not shown: an older overbar.ini's own PC row on is the Sound effects row's NHL 95 PC) */
        if (value && ob_game_get(&host, CD_SFX) != 2) { ob_game_set(&host, CD_SFX, 2); segacd_set_sfx(0); pcsfx_set_sfx(1); }
        return;
    }
    if (index == CD_WHITEICE) { whiteice_set(value); return; }
    if (index == CD_BENCHFLOOR) { benchfloor_set(value); return; }
    if (index == CD_HATS) { hats_set(value); return; }
    if (index == CD_PCSPR) { pcspr_set(value); return; }
    if (index == CD_PCREF) { pcspr_ref_set(value); return; }
    if (index == CD_FIGHTCHEAT) { SDL_AtomicSet(&fight_cheat_on, value); return; }
    if (index == CD_DEBUGPER) { debugcodes_period(value); return; }
    if (index == CD_PCREFPHYS) {                          /* (Visual only: the picture's; Full: RULE_REFEREE, a game rule) */
        pcspr_ref_phys_set(value == 1);
        rule_from_row("referee_in_play", RULE_REFEREE, value == 2);
        return;
    }
    if (index == CD_PCLOGO) { pcspr_logo_set(value == 3 ? 0 : value); logocolor_ice(value == 3); return; }   /* (Realistic: the game's own crest, the roster set's full-colour centre ice over it) */
    if (index == CD_PCANTHEM) { pcsong_set(value); anthem_rule_sync(1); return; }
    if (index == CD_WIDESCREEN) { host.widescreen = value != 0; return; }   /* (hook_frame keeps the two rows alike) */
    if (index == CD_ROSTERMENU) { rosters_menu_set(value); return; }
    if (index == CD_PCBOARD) { pcled_set(PCLED_BOARD, value); return; }
    if (index == CD_PCCLOCK) { pcled_set(PCLED_CLOCK, value); return; }
    if (index == CD_PCSCORE) { pcled_set(PCLED_SCORE, value); return; }
    if (index == CD_PCPOPUP) { pcled_set(PCLED_POPUP, value); return; }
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
        cd_restart = F.thread != NULL;
        return;
    }
    if (index < 0 || index >= CD_ROWS) return;
    rule_from_row(cd_rows[index].key, cd_rows[index].rule, value);
}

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

/* the referee row reads Full while RULE_REFEREE is on (the Game rules page can turn it on and off too) */
static void ref_row_sync(void)
{
    if (!host.game_ready || !F.opt_values) return;
    int i = option_index("rules.referee_in_play");
    if (i < 0) return;
    int row = ob_game_get(&host, CD_PCREFPHYS), on = F.opt_values[i] != 0;
    if (on && row != 2) ob_game_set(&host, CD_PCREFPHYS, 2);
    else if (!on && row == 2) { ob_game_set(&host, CD_PCREFPHYS, 1); pcspr_ref_phys_set(1); }
}

/* the anthems' row and RULE_ANTHEM (the game's wait for the anthem, so every machine of a session waits the same): the rule
 * is the set the row asks for that this machine has (the other when only it was found, off when neither was); a change on
 * the Game rules page shows on the row */
static int anthem_rule_of(int row)
{
    int f95 = pcsong_found95(), f96 = pcsong_found96();
    if (row == 1) return f95 ? 1 : f96 ? 2 : 0;
    if (row == 2) return f96 ? 2 : f95 ? 1 : 0;
    return 0;
}
static void anthem_rule_sync(int row_changed)
{
    static int last = -1;
    if (!host.game_ready || !F.opt_values) return;
    int i = option_index("rules.anthems");
    if (i < 0) return;
    int rule = F.opt_values[i], row = ob_game_get(&host, CD_PCANTHEM);
    if (!row_changed && last >= 0 && rule != last) {       /* (the Game rules page changed it) */
        last = rule;
        if (row != rule) ob_game_set(&host, CD_PCANTHEM, rule);
        pcsong_set(rule);
        return;
    }
    if (!pcsong_searched()) return;                       /* (the files are still being looked for: the rule as it is) */
    int want = anthem_rule_of(row);
    if (want != rule) rule_from_row("anthems", RULE_ANTHEM, want);
    last = F.opt_values[i];
}

/* the PC goal siren's row and RULE_SIREN (the announcer's wait for the siren, RULE_ANNOUNCE 2, so every machine of a session
 * waits the same): the rule is on while the row is and this machine has the PC's file; a change on the Game rules page shows on
 * the row */
static void siren_rule_sync(int row_changed)
{
    static int last = -1;
    if (!host.game_ready || !F.opt_values) return;
    int i = option_index("rules.goal_siren");
    if (i < 0) return;
    int rule = F.opt_values[i], row = ob_game_get(&host, CD_PCSIREN);
    if (!row_changed && last >= 0 && rule != last) {       /* (the Game rules page changed it) */
        last = rule;
        if (row != rule) ob_game_set(&host, CD_PCSIREN, rule);
        pcsfx_set_goal(rule);
        return;
    }
    if (!pcsfx_searched()) return;                        /* (the file is still being looked for: the rule as it is) */
    int want = row && pcsfx_found();
    if (want != rule) rule_from_row("goal_siren", RULE_SIREN, want);
    last = F.opt_values[i];
}

/* the disc's intro movie (segacd_intro_hook, the game's thread): the window's loop plays it, this waits */
static SDL_atomic_t intro_state;                         /* 1 asked for, 2 playing, 0 none */
static void intro_hook(void)
{
    if (F.session || !segacd_disc()) return;           /* (a session's machines keep step: no movie) */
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
            if (segacd_disc() && !F.session && ob_game_get(&host, CD_INTRO))
                segacd_movie_prepare(segacd_disc(), "HOCKEY.SEG", SDL_AtomicGet(&cd_dedither), SDL_AtomicGet(&cd_smooth), SDL_AtomicGet(&cd_colour),
                                     SDL_AtomicGet(&cd_split), intro_base, beside("rife-v4.6"));
        }
    }
    if (st == 1) SDL_AtomicSet(&intro_state, segacd_movie_start(segacd_disc(), "HOCKEY.SEG", F.dev, F.rate, SDL_AtomicGet(&cd_dedither),
                                                                        SDL_AtomicGet(&cd_smooth), SDL_AtomicGet(&cd_colour), SDL_AtomicGet(&cd_split), intro_base,
                                                                        beside("rife-v4.6")) ? 2 : 0);
    else if (st == 2 && !segacd_movie_tick()) SDL_AtomicSet(&intro_state, 0);
    if (st && !SDL_AtomicGet(&intro_state)) {           /* (over or skipped: black until the game's next frame, not the screen before the movie) */
        SDL_LockMutex(F.lock);
        for (int i = 0; i < WIDE_MAX_W * 240; i++) F.picture[i] = 0xFF000000u;
        SDL_AtomicSet(&F.fresh, 1);
        SDL_UnlockMutex(F.lock);
    }
}

/* the Sound effects row says which of its discs were not found (cartridge / Sega CD / NHL 95 PC: those choices do nothing then) */
static void sfx_label(void)
{
    static char lb[96];
    int cd = segacd_searched() && !segacd_disc(), pc = pcsfx_searched() && !pcsfx_sfx_found();
    snprintf(lb, sizeof lb, "Sound effects%s", cd && pc ? " (no Sega CD or NHL 95 PC disc)" : cd ? " (no Sega CD disc)" : pc ? " (no NHL 95 PC disc)" : "");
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

/* the announcer's row says so when no XBRUCE2.VIV was found beside the program */
static void pa_no_file(void)
{
    static int done;
    static char label[64];
    if (done || !announcer_searched()) return;
    done = 1;
    if (announcer_found()) return;
    snprintf(label, sizeof label, "%s (no NHL 95 PC disc)", cd_opts[CD_ANNOUNCER].label);
    cd_opts[CD_ANNOUNCER].label = label;
}

/* the New voice clips row says so when no voice-clips folder was found (on, it then does nothing: the retail voices as they are) */
static void vc_no_file(void)
{
    static int done;
    static char label[64];
    if (done || !voiceclips_searched()) return;
    done = 1;
    if (voiceclips_found()) return;
    snprintf(label, sizeof label, "%s (no voice clips found)", cd_opts[CD_VOICECLIPS].label);
    cd_opts[CD_VOICECLIPS].label = label;
}

/* the hats' row says so when no NHL 94 SNES ROM was found beside the program */
static void hats_no_file(void)
{
    static int done;
    static char label[64];
    if (done || !hats_searched()) return;
    done = 1;
    if (hats_found()) return;
    snprintf(label, sizeof label, "%s (no NHL 94 SNES ROM found)", cd_opts[CD_HATS].label);
    cd_opts[CD_HATS].label = label;
}

/* the PC sprites' row says so when no NHL 95 PC sprite files were found */
static void pcspr_no_file(void)
{
    static int done;
    static char label[64];
    if (done || !pcspr_searched()) return;
    done = 1;
    if (pcspr_found()) {                                  /* (the sprites are there: are the centre ice logos?) */
        static char lg[96];
        if (!pcspr_logos()) { snprintf(lg, sizeof lg, "%s (no logos in the NHL 95 PC files found)", cd_opts[CD_PCLOGO].label); cd_opts[CD_PCLOGO].label = lg; }
        else if (pcspr_logos() == 1) { snprintf(lg, sizeof lg, "%s (no NHL94PC folder found)", cd_opts[CD_PCLOGO].label); cd_opts[CD_PCLOGO].label = lg; }   /* (NHL 94 PC then shows NHL 95 PC's) */
        return;
    }
    snprintf(label, sizeof label, "%s (no NHL 95 PC disc)", cd_opts[CD_PCSPR].label);
    cd_opts[CD_PCSPR].label = label;
    static char lg2[96];
    snprintf(lg2, sizeof lg2, "%s (no NHL 95 PC disc)", cd_opts[CD_PCLOGO].label);
    cd_opts[CD_PCLOGO].label = lg2;
}

/* the PC siren and horn rows say so when no PCFF001.DIG was found */
static void pcsfx_no_file(void)
{
    static int done;
    static char label[2][64];
    if (done || !pcsfx_searched()) return;
    done = 1;
    if (pcsfx_found()) return;
    snprintf(label[0], sizeof label[0], "%s (no NHL 95 PC disc)", cd_opts[CD_PCSIREN].label);
    snprintf(label[1], sizeof label[1], "%s (no NHL 95 PC disc)", cd_opts[CD_PCHORN].label);
    cd_opts[CD_PCSIREN].label = label[0];
    cd_opts[CD_PCHORN].label = label[1];
    static char lg[64];
    snprintf(lg, sizeof lg, "%s (no NHL 95 PC disc)", cd_opts[CD_CROWD_PC].label);
    cd_opts[CD_CROWD_PC].label = lg;
}
static void pcsfx_no_progs(void)
{
    static int done;
    if (done || !pcsfx_searched()) return;
    done = 1;
    sfx_label();
}

/* the anthems' row says which game's discs were not found (the other's anthems play then) */
static void pcsong_no_file(void)
{
    static int done;
    static char label[96];
    if (done || !pcsong_searched()) return;
    done = 1;
    int f95 = pcsong_found95(), f96 = pcsong_found96();
    if (f95 && f96) return;
    snprintf(label, sizeof label, "%s (%s)", cd_opts[CD_PCANTHEM].label,
             !f95 && !f96 ? "no NHL 95 or 96 PC disc" : !f96 ? "no NHL 96 PC disc: 95's play" : "no NHL 95 PC disc: 96's play");
    cd_opts[CD_PCANTHEM].label = label;
}

/* the colour photos' row says so when neither PC game's portraits were found */
static void pc_no_files(void)
{
    static int done;
    if (done || !cardcolor_searched()) return;
    done = 1;
    if (!cardcolor_found()) cd_opts[CD_PCPHOTOS].label = "Colour player photos (no NHL 95 or 94 PC files found)";
}

static void game_page_init(void)
{
    static const char *const labels[CD_ROWS] = { "Sega CD skating", "Sega CD corner bounce", "Sega CD penalty shot box",
                                                  "Sega CD playoff password", "Sega CD shot data fix", "Sega CD uniforms",
                                                  "Sega CD sound choices", "Sega CD song timing", "Sega CD period end", "PC between-play pause", "Fighting", "Fight ratings", "Rink announcer: when he speaks",
                                                  "Double minors and majors", "Fake shot", "Drop pass", "Shot blocking", "Goalie saves",
                                                  "Ticker highlights", "Penalty call", "PC animation timing", "Face-offs", "Three stars", "Passing", "One-timers", "Bench fall", "Stanley Cup celebration", "Lines", "Celebrating with the puck", "Skip between plays" };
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
    cd_opts[CD_CROWD_PC] = (ob_game_opt){ "crowd_pc", "PC crowd bed", cd_off_on, 2, 0, 0, 4 };
    static const char *const organ[3] = { "Genesis", "Sega CD", "NHL 95 PC" };
    cd_opts[CD_ORGAN] = (ob_game_opt){ "rink_organ", "Rink organ", organ, 3, 1, 0, 4 };         /* (NHL 95 PC's two crowd voices, on the same crowd meter) */
    cd_opts[CD_CROWD_PCVOL] = (ob_game_opt){ "crowd_pc_vol", "PC crowd volume", (const char *const *)vols, CROWD_VOLS, CROWD_VOL_100, 0, 4 };
    static const char *const react[2] = { "Cartridge", "NHL 95 PC" };
    cd_opts[CD_CROWD_REACT] = (ob_game_opt){ "crowd_react", "Crowd reactions", react, 2, 0, 0, 4 };
    static const char *const timing[2] = { "Genesis", "NHL 95 PC" };
    cd_opts[CD_MUSIC_TIMING] = (ob_game_opt){ "music_timing", "In-game music timing", timing, 2, 0, 0, 3 };   /* (when the organ plays: the source stays the Music and PC crowd bed rows')*/   /* (when the crowd rises and its cheers, boos and groans) */
    static const char *const voice[3] = { "off", "speech only", "speech and music" };   /* (speech only: Ron Barr alone as on the disc) */
    cd_opts[CD_VOICE] = (ob_game_opt){ "cd_voice", "Ron Barr scouting voice", voice, 3, 0, 0, 3 };
    cd_opts[CD_SCREENS] = (ob_game_opt){ "cd_screens", "Opening screens", music, 2, 0, 0, 3 };
    cd_opts[CD_TITLE] = (ob_game_opt){ "cd_title", "Title page", music, 2, 0, 0, 3 };
    cd_opts[CD_INTRO] = (ob_game_opt){ "cd_intro", "Intro movie", cd_off_on, 2, 0, 0, 3 };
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
    static const char *const sfx_from[3] = { "cartridge", "Sega CD", "NHL 95 PC" };
    cd_opts[CD_SFX] = (ob_game_opt){ "cd_sfx", "Sound effects", sfx_from, 3, 0, 0, 3 };   /* (the PC's too: pc_sfx stays, unshown, for the ini) */
    static const char *const sfx_limit[2] = { "cartridge (limited)", "all sounds" };
    cd_opts[CD_SFXALL] = (ob_game_opt){ "sound_limit", "Sound limit", sfx_limit, 2, 0, 0, 3 };   /* (this machine's sound only) */
    cd_opts[CD_ANNOUNCER] = (ob_game_opt){ "pc_announcer", "Rink announcer", cd_off_on, 2, 1, 0, 4 };   /* (NHL 95 PC's voice: goals, penalties, the last minute, the three stars) */
    cd_opts[CD_VOICECLIPS] = (ob_game_opt){ "voice_clips", "New voice clips", cd_off_on, 2, 0, 0, 4 };   /* (this machine's sound only; off by default, on in Recommended) */
    {   static const char *const hp[] = {
            "The Sega CD's skating speed, a touch different from the cartridge.", "The puck's bounce off the corners, as on the Sega CD.",
            "The penalty shot box takes the pad, as on the Sega CD.", "The Sega CD's playoff password rules.",
            "The Sega CD's fix for the shot data.", "The Sega CD's uniform colours for each team.",
            "The Sega CD's sounds: the ding at line changes and breaks.", "Songs play when the Sega CD plays them: in the second half of a period.",
            "At a period's end the Sega CD goes straight to the song.",
            "NHL 95 PC's between-play time: play waits a moment after a goal, penalty or penalty shot before the face off, and at every whistle the players and the referee skate from where they were to the face off spot instead of appearing there.",
            "NHL 93's fights: a hard check between two fighters can start one (B low punch, C high punch, A grab).",
            "Who fights, and how hard, when Fighting is on. Cartridge: the 94 cartridge's fighting values, which only a handful of players are high enough in to start a fight. NHLPA 93 + NHL 96: every skater's rating from your NHLPA 93 cartridge and NHL 96 PC disc, by name (in both: the two together), on NHL 93's scale; a player in neither gets one from his penalty minutes or the cartridge's value. Online, the host's files decide.",
            "When the rink announcer speaks. Right after the goal or penalty, as on NHL 95 PC: play waits until he is done (the goal celebration lasts as long as the speech, with or without the between-play pause). After the goal song: a home goal's speech starts when the song ends. Talks over the face off: the cartridge's pace.",
            "NHL 96 Genesis's double minors: a check that knocks a skater down for Roughing or Cross Check is 4 minutes. NHL rules: a power play goal also ends only the first 2 minutes of a double minor, and never a major.",
            "NHL 95's fake shot. NHL 95 PC: press B or A early in the wind up and he pulls the puck back. NHL 95 Genesis: let go of A with the puck in the attacking zone and he winds up a shot that does not go.",
            "NHL 95's drop pass. NHL 95 PC: a pass to a team-mate trailing you in the attacking zone is left on the ice for him. NHL 95 Genesis: press A with the pad pulled back.",
            "NHL 95's shot blocks. NHL 95 PC: A with no one in reach dives, slides or kneels in front of a shot, and defenders do it themselves. NHL 95 Genesis: A while a shooter winds up (or just after the shot) kneels to block, and defenders in the shot's line do it too.",
            "Which save the goalie makes, by another game's rules. NHL 95 PC: falls back and to the stick or glove side. NHL 96 Genesis: straight on blocks, low catches and reach out saves. NHL 95 Genesis: dives and high saves, aimed at the puck. NHL 96 PC: 95 PC's, with toe and kick saves. With 95 PC and 96 PC he also poke checks a puck carrier close by and kneels on the puck to freeze it with an attacker on him. When and where he saves, and how often, stay the cartridge's. The saves show in NHL 95 PC's pictures with PC player sprites on; otherwise as the cartridge's closest save.",
            "The other games on the score ticker. Cartridge: they have played 0 to 2 periods when your game starts, so the first highlight can come at the first intermission at the earliest. From the pregame: they may have played all 3, so a close one goes to overtime and its highlight plays at the Start Game screen.",
            "Who calls a penalty. Cartridge: the picture fades out to the penalty screen and fades back in. PC referee: as in NHL 95 PC, no fade at the whistle; the referee skates to the timekeeper's side, turns to face you and signals the penalty, then the picture cuts to the penalty screen and cuts back after it. Only with the referee in play (PC referee: Full); otherwise the cartridge's way.",
            "How long some animations last. NHL 95 PC: a hold and the held player's flailing last 30 frames, not 40; a goal scorer's raised fist is held 16, not 8; the goalie's ready stance waits as long as in NHL 95 PC in each direction, between his two ready moves. The hold changes play a little.",
            "How the centres take a face off. Cartridge: a computer centre readies at once and swings at a random moment, and the winner comes from where both sticks are at the drop. NHL 95 PC: as in NHL 95 PC, each centre holds his stance first, then readies; a swing close to the drop locks his stick where it was, and an early one is only a poke; when the winner's direction is random it is the other way round from the cartridge's. The winner's odds leave out NHL 95 PC's face-off ratings (the cartridge's players have none). PC player sprites show the PC's stance and swing.",
            "The three stars of the game. Cartridge: a \"Stars of the Game\" box in the referee's window at the final horn. NHL 95 PC: after the game, each star is announced (third star first) and skates out from the bench, around the ice and back, as in NHL 95 PC, picked by its rules. B or C skips it.",
            "How passes go. NHL 95 PC: its pass speed (no extra speed for odd ratings), its hop on long passes and its pass sounds; the computer passes by NHL 95 PC's rules (drop passes to a trailing team-mate, never across its own slot, a goalie only with the lane clear); the receiver skates to a slow pass and a pass counts as completed only when he has it.",
            "How one-timers go. NHL 95 PC: pass with B, then press C while the puck is on its way and you take the receiver, aim with the pad, and he shoots it as it reaches his stick (at half his shot speed, plus a little); B or A early in his wind up fakes it. A with the puck is a line change at once (no one-timer pass on A), as on the PC; A with the pad pulled back is still the drop pass with NHL 95 Genesis's drop pass on.",
            "A player checked over the boards at a bench. Cartridge: he flips into the boards, lies on the ice and gets up. NHL 95 PC: as in NHL 95 PC, he goes over the boards into the bench, then hops back over them onto the ice. Random: either one, picked at each fall. Which hits put a player over the bench boards stays the cartridge's. PC player sprites show NHL 95 PC's fall; the cartridge's fall keeps the cartridge's pictures.",
            "When the cup is won. Cartridge: at the final horn of the game that wins the Stanley Cup, a winning skater skates to the middle with the cup overhead. NHL 95 PC: as in NHL 95 PC, the camera goes to the bench, the winning skater nearest the bench door skates there and turns to face it, the presenter brings the cup out and hands it over, the winner lifts it and skates off with it while the presenter applauds, and his team-mates gather in the middle. The presenter shows only with PC player sprites on (the cartridge has no picture of him).",
            "How a team's lines go. Cartridge: three even strength lines (Sc1, Sc2, Chk), each with its own defence pair. NHL 95 PC: as in NHL 95 PC, four forward lines (Ln1 to Ln4) and three defence pairs; each forward line change puts the next pair on, so the pairs turn over on their own. At even strength the line change box offers A, B and C: the three forward lines not just on. Lines 1 to 3 and the pairs are the line editor's Sc1, Sc2 and Chk (their forwards, their defence), with no man on two of them: where the roster's own lines share a man, the best one left takes his place. Line 4 is the roster set's fourth line, or the best three forwards left. The computer changes lines by the PC coach: four lines when the score is close, the top lines late when behind.",
            "The puck at the final horn of a win. Cartridge: the winner who has it keeps it while his team celebrates, and if a celebration cuts off a shot he was winding up, he cannot skate until C is pressed again. NHL 95 PC: as in NHL 95 PC, he leaves the puck where it is at the horn and skates between celebrations like the others.",
            "Skipping the wait between plays. Off: you watch it. B or C (NHL 95 PC): as in NHL 95 PC, pressing B or C while the PC between-play pause holds the face off (the skate to the spots, the announcer, the anthem) ends it: the picture fades in with everyone at his spot and the board's message gone. The announcer finishes his line. The three stars after the game are skipped with B or C too, as in NHL 95 PC." };
        for (int k = 0; k < CD_ROWS; k++) game_help[k] = hp[k];
        game_help[CD_ROSTERS] = "Who plays: the cartridge's rosters (1992-93 at the trade deadline), the Sega CD's (1992-93 after the expansion draft), or 1993-94's on opening night or after the trade deadline, or a set of rosters in the rosters folder (the game restarts to change them).";
        game_help[CD_ROSTERMENU] = "A Rosters line on the game's own setup menu, under Play Mode, to choose the rosters there (not in an online game).";
        game_help[CD_MUSIC] = "Where the songs come from: the cartridge or the Sega CD disc.";
        game_help[CD_CROWD] = "The cartridge's crowd noise, which swells with the crowd meter.";
        game_help[CD_CROWD_CARTVOL] = "How loud the cartridge's crowd is.";
        game_help[CD_CROWD_CD] = "The Sega CD disc's crowd bed (track 2).";
        game_help[CD_CROWD_CDVOL] = "How loud the Sega CD crowd is.";
        game_help[CD_CROWD_PC] = "NHL 95 PC's crowd, from your NHL 95 PC files: its two crowd voices played as the PC game plays them from the crowd level (Crowd reactions says whose level), and nothing else: the rink organ has its own row.";
        game_help[CD_ORGAN] = "Which music plays for the rink organ during a game (In-game music timing says when). Genesis: the cartridge's FM songs, even with the Sega CD's music on. Sega CD: the disc's tracks of the same songs (the cartridge's where the disc has none). NHL 95 PC: the PC game's own organ and rock cues for the home team, from your NHL 95 PC files (the Sega CD's, else the cartridge's, where they are not found).";
        game_help[CD_MUSIC_TIMING] = "When the rink organ plays during a game. Genesis: the cartridge's moments (each period's start, a power play at the face off, late in a period, two seconds after a home goal, late in the third). NHL 95 PC: the PC game's (at the whistle for an offside, icing or a frozen puck, at a home goal, a power play, each period after the first; it stops at the drop). The organ is the PC crowd bed's NHL 95 PC cues, else the Sega CD's songs; the cartridge's own songs keep the Genesis timing.";
        game_help[CD_CROWD_PCVOL] = "How loud NHL 95 PC's crowd is.";
        game_help[CD_CROWD_REACT] = "When the crowd gets loud, and its cheers, boos and groans: the cartridge's, or NHL 95 PC's (its own crowd level for each hit, shot, save, post, goal and penalty, its boo and groan from your NHL 95 PC files, the cartridge's cheers and boos kept quiet). The PC crowd bed follows whichever is chosen.";
        game_help[CD_VOICE] = "Ron Barr's scouting lines from the disc; speech and music plays them over the scouting song.";
        game_help[CD_SCREENS] = "The opening screens: the cartridge's or the disc's.";
        game_help[CD_TITLE] = "The title page: the cartridge's or the disc's.";
        game_help[CD_INTRO] = "The disc's opening movie before the title.";
        game_help[CD_SPLIT] = "A side by side demo of the intro movie: the left half as the disc plays it, the right half de-dithered, colour enhanced and at 30 fps.";
        game_help[CD_SFX] = "Which game's sound effects play. Cartridge: its own. Sega CD: the disc's. NHL 95 PC: the PC game's, from its disc image, each where the PC game plays it: the checks, the boards and the glass, the posts, the puck off a body or a goalie, the stick, shots and passes, the skates, the whistle at a penalty, the penalty box's beeps and the face off's stick. The PC game's FM effects (the face off's whistle, the puck bouncing on the ice) are not played: the cartridge's stay there, as do the fights' hits. The siren, the horn and the crowd have their own rows.";
        game_help[CD_SFXALL] = "The cartridge plays at most 5 FM notes and one sample at once, songs and sound effects together: a new sound cuts an older one, and a sample is refused while a higher priority one plays (the puck pickup most often). All sounds plays every sound, with the cartridge's own instruments and samples, on more channels. Only the sound changes.";
    }
    ob_game_set_help(game_help);
    announcer_start();
    voiceclips_start();
    hats_start();
    pcstars_start();
    pcspr_start();
    pcled_start();
    pcsfx_start();
    pcsong_start();
    fightrate_start();
    if (!fightrate_found93() || !fightrate_found96()) {   /* (the row says which files were not found) */
        static char fl[96];
        snprintf(fl, sizeof fl, "%s (%s)", cd_opts[CD_FIGHTRATE].label, !fightrate_found93() && !fightrate_found96() ? "no NHLPA 93 or NHL 96 PC found" : !fightrate_found93() ? "no NHLPA 93 cartridge found" : "no NHL 96 PC disc found");
        cd_opts[CD_FIGHTRATE].label = fl;
    }
    cd_opts[CD_PCSIREN] = (ob_game_opt){ "pc_goal_siren", "PC goal siren", cd_off_on, 2, 1, 0, 4 };   /* (NHL 95 PC's siren in place of the cartridge's) */
    cd_opts[CD_PCHORN] = (ob_game_opt){ "pc_period_horn", "PC end of period horn", cd_off_on, 2, 1, 0, 4 };
    static const char *const pcsfx_vals[2] = { "Cartridge", "NHL 95 PC" };
    cd_opts[CD_PCSFX] = (ob_game_opt){ "pc_sfx", NULL, pcsfx_vals, 2, 0, 0, 4 };   /* (no row: the Sound effects row's NHL 95 PC, kept for an older ini) */   /* (NHL 95 PC's hits, boards, posts, puck, skates and whistles) */
    cd_opts[CD_PCSPR] = (ob_game_opt){ "pc_sprites", "PC player sprites", cd_off_on, 2, 0, 0, 4 };
    cd_opts[CD_PCREF] = (ob_game_opt){ "pc_referee", "Referee on the ice", cd_off_on, 2, 1, 0, 4 };   /* (NHL 95 PC's referee skating with the play and dropping the puck) */
    static const char *const ref_phys[3] = { "off", "visual only", "full" };   /* (an older ini's "on" is not one: the default, visual only) */
    cd_opts[CD_PCREFPHYS] = (ob_game_opt){ "pc_referee_bumps", "Referee physics", ref_phys, 3, 1, 0, 4 };   /* (NHL 95 PC's checkcx for the referee: his side only, or in play) */
    static const char *const fight_cheat[2] = { "off", "on" };
    cd_opts[CD_FIGHTCHEAT] = (ob_game_opt){ "debug_fight_cheat", "Debug: typed codes", fight_cheat, 2, 0, 0, 4 };
    static const char *const debug_per[2] = { "off", "on" };
    cd_opts[CD_DEBUGPER] = (ob_game_opt){ "debug_period_lengths", "Debug: period lengths", debug_per, 2, 0, 0, 4 };
    cd_opts[CD_PCLOGO] = (ob_game_opt){ "pc_centre_logo", "Centre ice logo", cd_logo_pc, 4, 1, 0, 4 };   /* (the cartridge's crest, NHL 95 PC's, NHL 94 PC's, or the roster set's full-colour one) */
    static const char *const red_line[2] = { "Cartridge", "Realistic" };
    cd_opts[CD_ICETEXT] = (ob_game_opt){ "centre_ice_text", "Centre ice arena text", cd_off_on, 2, 0, 0, 4 };   /* (with Realistic: the arena's name round the centre ice) */
    cd_opts[CD_ICELINE] = (ob_game_opt){ "centre_red_line", "Centre red line", red_line, 2, 0, 0, 4 };   /* (with Realistic: the season's own red line) */
    static const char *const anthem_of[3] = { "Off", "NHL 95 PC", "NHL 96 PC" };
    cd_opts[CD_PCANTHEM] = (ob_game_opt){ "pc_anthems", "National anthems", anthem_of, 3, 0, 0, 4 };   /* (NHL 95 PC's FM songs or NHL 96 PC's recordings, played before the
                                                                                                         * first face off; off by default: RULE_ANTHEM's wait changes the game, on in Recommended) */
    cd_opts[CD_HATS] = (ob_game_opt){ "snes_hats", "Hat trick hats", cd_off_on, 2, 1, 0, 4 };   /* (NHL 94 SNES: hats on the ice after a home skater's third goal) */
    cd_opts[CD_WHITEICE] = (ob_game_opt){ "white_ice", "White ice", cd_off_on, 2, 0, 0, 4 };   /* (the PC games' white rink in place of the cartridge's pale cyan) */
    static const char *const floor_look[2] = { "Genesis", "PC" };
    cd_opts[CD_BENCHFLOOR] = (ob_game_opt){ "bench_floor", "Bench/box floor", floor_look, 2, 0, 0, 4 };   /* (NHL 95 PC's grey floors in place of the ice's colour) */
    static const char *const shape[2] = { "4:3", "16:9" };
    cd_opts[CD_WIDESCREEN] = (ob_game_opt){ "widescreen", "Widescreen", shape, 2, host.widescreen ? 1 : 0, 0, 4 };   /* (each machine its own: wide.c) */
    cd_opts[CD_PCPHOTOS] = (ob_game_opt){ "pc_photos", "Colour player photos", cd_off_on, 2, 1, 0, 4 };
    static const char *const led_board[2] = { "Cartridge", "NHL 95 PC LED" }, *const led_pc[2] = { "Cartridge", "NHL 95 PC" };
    cd_opts[CD_PCBOARD] = (ob_game_opt){ "pc_led_board", "Message board", led_board, 2, 0, 0, 4 };   /* (NHL 95 PC's LED board in place of the goal, injury and penalty shot boxes) */
    static const char *const led_clock[6] = { "Cartridge", "NHL 95 PC", "LED", "LED green", "LED colour", "LED short" }, *const led_score[3] = { "Two-line", "One-line", "NHL 92" };
    cd_opts[CD_PCCLOCK] = (ob_game_opt){ "pc_clock_score", "Clock and score", led_clock, 6, 0, 0, 4 };   /* (its scoreboard's clock and scores in place of the two boxes, or the two boxes in its LED board's style) */
    cd_opts[CD_PCSCORE] = (ob_game_opt){ "pc_score_box", "Score box", led_score, 3, 0, 0, 4 };   /* (with an LED Clock and score: the score box in two lines or one; NHL 92: the crests over the scores) */
    cd_opts[CD_PCPOPUP] = (ob_game_opt){ "pc_popup_text", "Pop-up text", led_pc, 2, 0, 0, 4 };       /* (its call banners in place of the referee window's text) */
        game_help[CD_PCBOARD] = "NHL 95 PC's LED message board in the top left of the rink, from your NHL 95 PC disc image: the goal, the penalty, the penalty shot and the injury, with its pictures, in place of the cartridge's boxes.";
        game_help[CD_PCCLOCK] = "The clock box and the score box. NHL 95 PC: its scoreboard, from your NHL 95 PC disc image: its clock and period in place of the clock box, and its crests, scores, line and line energy in place of the score box. LED: the cartridge's own two boxes, where they are and with what they show (the period and clock over the EA logo, each team and its score), drawn in the style of NHL 95 PC's LED message board: its black frame, dotted face and yellow lettering. LED green and LED colour: the EA logo as LED dots, green or in its own colours. LED short: the period and clock alone, in a box as tall as the PENALTY banner.";
        game_help[CD_PCSCORE] = "With an LED Clock and score: the score box in two lines (each team and its score, as the cartridge's), or in one line as tall as the PENALTY banner. NHL 92: the cartridge's score box laid out as NHL 92's, each team's crest over its score (the away team's on the left), the crest of the jersey it wears, in full colour; with any Clock and score but NHL 95 PC, and no PC files needed.";
        game_help[CD_PCPOPUP] = "NHL 95 PC's call banners (OFFSIDE, ICING, PENALTY, FACE-OFF ...), from your NHL 95 PC disc image, in place of the text under the referee's window, and where the cartridge puts that text: under the referee, or on its line on the penalty screen.";
    cd_opts[CD_ALTJERSEY] = (ob_game_opt){ "alt_jerseys", "Alternate jerseys", cd_off_on, 2, 0, 0, 2 };   /* (the select-sides screen: Up / Down for a team's jersey) */
    cd_opts[CD_CLASSICJERSEY] = (ob_game_opt){ "classic_jersey_edits", "Classic jersey edits", cd_off_on, 2, 0, 0, 2 };   /* (rosters/jerseyfixes-classic.txt: classicjersey.c, Abdul 2026-11-30) */
    cd_opts[CD_FULLLOGOS] = (ob_game_opt){ "full_colour_logos", "Full-colour logos", cd_off_on, 2, 0, 0, 2 };   /* (a roster set's art/logos/rgba, art/ice/rgba: logocolor.c) */
    cd_opts[CD_OLYMPICS] = (ob_game_opt){ "olympics", "Olympic tournament", cd_off_on, 2, 0, 0, 2 };   /* (New Tournament on the setup menu: olympics.c; Team 1 picks the country there, Abdul 2026-11-29) */
        game_help[CD_ANNOUNCER] = "NHL 95 PC's rink announcer: goals, penalties, last minute. The Sega CD's music is turned down while he speaks, and he waits for Ron Barr.";
        game_help[CD_VOICECLIPS] = "New voices (the voice-clips folder) for what the retail voices never said, inside their sentences: the rink announcer's new teams and the Olympic nations, fighting and instigating, four minutes; the highlight line's rinks and teams; and, with Ron Barr scouting voice on and the Sega CD disc, the scouting report's welcome, team and player write-ups for the 1993-94, 2025-26 and Olympic roster sets. Each follows its own voice's row, and says nothing without that voice's files. Not in online play's scouting report.";
        game_help[CD_PCSIREN] = "NHL 95 PC's goal siren, from your NHL 95 PC files, in place of the cartridge's.";
        game_help[CD_PCHORN] = "NHL 95 PC's horn at the end of a period, from your NHL 95 PC files.";
        game_help[CD_PCSPR] = "NHL 95 PC's skaters and goalies, from your NHL 95 PC files.";
        game_help[CD_PCREF] = "A referee skating on the ice, NHL 95 PC's, from your NHL 95 PC files.";
        game_help[CD_FIGHTCHEAT] = "A debug aid: with this on, type a code on the keyboard during a game. FIGHT: the next check between two skaters starts a fight (Fighting must be on). HOMEGOAL / AWAYGOAL: a goal for that team. PSHOT: a penalty shot. PENALTY: a random minor penalty. INJURY: a random injury. Each happens once, then waits to be typed again. Off in online play.";
        game_help[CD_DEBUGPER] = "A debug aid: with this on, the setup menu's Per. Length also offers 30 Seconds and 5 Seconds. Off in online play.";
        game_help[CD_PCREFPHYS] = "The referee on the ice and the play, as in NHL 95 PC. Visual only: skaters who run into him bump him aside, and play is unchanged. Full: he is in play: skaters bounce off him, the puck deflects off him, a pad player's check knocks him down, and every third knock down is a roughing penalty (a game rule: online, the host's).";
        game_help[CD_PCLOGO] = "The logo at centre ice: the cartridge's, NHL 95 PC's, or NHL 94 PC's (NHL 95's where 94 has none) from your PC game files, or Realistic: the home team's centre ice as the team paints it that season, in full colour, where the roster set has it (the cartridge's elsewhere).";
        game_help[CD_PCANTHEM] = "The national anthems before the first face off: NHL 95 PC's songs or NHL 96 PC's recordings, from your PC game discs (the other when one is missing). The crowd cheers over the last bars, as the PC's does.";
        game_help[CD_HATS] = "Hats thrown on the ice after a home skater's third goal.";
        game_help[CD_WHITEICE] = "The PC games' white rink instead of the pale cyan one.";
        game_help[CD_BENCHFLOOR] = "The floors of the benches, the penalty boxes and the timekeeper's stall: the Genesis's (the ice's colour) or NHL 95 PC's greys. Drawn only: play is unchanged.";
        game_help[CD_PCPHOTOS] = "Player photos in colour.";
        game_help[CD_ALTJERSEY] = "Choose each team's jersey on the select-sides screen (Up / Down): its usual one, the other team's colours of it (home or away), or a roster set's alternate jerseys.";
        game_help[CD_ICETEXT] = "With the Realistic centre ice logo: the arena's name painted round the centre ice that season (inside the faceoff circle or outside it), and the small marks with it, where the roster set has them. Off: the logo and the circle alone.";
        game_help[CD_ICELINE] = "With the Realistic centre ice logo: the centre red line as the home team's rink painted it that season (solid, dashed, open or checkered), from the boards to the boards and through the logo, where the roster set has it. Cartridge: the game's own red line.";
        game_help[CD_CLASSICJERSEY] = "Your own edits to the classic roster sets' jerseys (the rosters folder's jerseyfixes-classic.txt, from NHL9X Studio's jersey editor): the cartridge's 1992-93 teams, the Sega CD's, and the 1993-94 sets', the Genesis colours and NHL 95 PC's. Off, or with no file: the jerseys as the games have them.";
        game_help[CD_FULLLOGOS] = "A roster set's team logos and centre ice in full colour, where the set has them: at the game's own pixels, blended into what is behind them. Off: the game's own 16-colour logos.";
        game_help[CD_OLYMPICS] = "Adds New Tournament to the setup menu's Play Mode (after Shootout): the 2026 Olympic men's tournament (Team 1 picks the country there), with a roster set that has the Olympic teams (2025-26 Opening Night or Trade Deadline): the 2026 format, every game a single game: three groups of four (3 points a win, 2 an overtime win, 1 an overtime loss), the twelve seeded on the groups, qualification (5 v 12 ... 8 v 9; the top four have a bye), quarterfinals, semifinals, and the bronze and gold medal games. Its own page between games: the group tables and the knockout games, with flags. New Playoffs stays the NHL's. Off: the cartridge's menu.";
    segacd_start();
    sfxall_start();                                       /* (after segacd_start: it follows the game's sound events after it) */
    cardcolor_start();
    segacd_intro_hook = intro_hook;
    fight_cheat_hook = native_fight_cheat_take;
    debugcodes_init(debug_offline);           /* (debug: FIGHT typed, mods/fight.c's checkfight) */
    jersey_colours_hook = jersey_colours;                 /* (the select-sides screen's jerseys: setplayercolors) */
    /* the presets: a quick select over the rows below (each row stays free to change; the row then reads Custom).
     * Cartridge = every row at its default; Sega CD = everything the disc gives, as the disc has it; Recommended =
     * the cartridge's game with the disc's presentation. -1 would leave a row alone (a new row starts there). */
    static signed char pv[3][CD_OPTS];
    for (int p = 0; p < 3; p++) for (int k = 0; k < CD_OPTS; k++) pv[p][k] = p == 1 ? 1 : 0;   /* Cartridge 0, Sega CD 1 */
    pv[1][CD_DEDITHER] = pv[1][CD_SMOOTH] = pv[1][CD_COLOUR] = pv[1][CD_MOVIELOOK] = 0;            /* (the movie as the disc has it) */
    pv[1][CD_SPLIT] = 0;                                                       /* (the 50/50 demo: off in every preset) */
    pv[1][CD_VOICE] = 1;
    pv[1][CD_PCPHOTOS] = 0;                                                    /* (not the disc's: the PC games') */
    pv[1][CD_ANNOUNCER] = 1;                                                  /* (95 PC's voice with the disc's sound, Abdul: they work together; it does nothing without 95 PC's files) */
    pv[1][CD_HOLD] = 0;                                                        /* (95 PC's pause: not the Sega CD's) */
    pv[2][CD_HOLD] = 0;                                                        /* (the PC between-play pause: a taste, off in Recommended) */
    pv[1][CD_ANNOUNCE] = 2;                                                    /* (after the goal song: the disc's goal song plays at the goal, then he speaks) */
    pv[2][CD_ANNOUNCE] = 1;                                                    /* (with the goal, as on the PC, in Recommended) */
    pv[1][CD_FIGHTRATE] = 0;                                                   /* (the fighters' ratings: not the Sega CD's; on in Recommended, they matter only with Fighting on) */
    pv[2][CD_FIGHTRATE] = 1;
    pv[1][CD_PENALTIES] = 0;                                                   /* (NHL 96 Genesis's double minors: not the Sega CD's; off in Recommended, it changes the 94 game) */
    for (int k = CD_FAKESHOT; k <= CD_GOALIE; k++) pv[1][k] = 0;              /* (NHL 95's moves and the goalie's saves: not the Sega CD's; the moves off in Recommended too, they change the 94 game) */
    pv[2][CD_GOALIE] = 1;                                                      /* (NHL 95 PC's saves in Recommended, Abdul 2026-11-28) */
    pv[1][CD_PENCALL] = 0;                                                     /* (the PC referee's call: not the Sega CD's; on in Recommended, it acts only with the referee in play, PC referee: Full) */
    pv[2][CD_PENCALL] = 1;
    pv[1][CD_PCTIMING] = 0;                                                    /* (NHL 95 PC's animation timing: not the Sega CD's; on in Recommended, Abdul 2026-11-28) */
    pv[2][CD_PCTIMING] = 1;
    pv[1][CD_FACEOFF] = 0;                                                     /* (NHL 95 PC's face off: not the Sega CD's; on in Recommended, Abdul's PC face offs) */
    pv[2][CD_FACEOFF] = 1;
    pv[1][CD_STARS] = 0;                                                       /* (NHL 95 PC's three stars: not the Sega CD's; on in Recommended) */
    pv[2][CD_STARS] = 1;
    pv[1][CD_PASSING] = 0;                                                     /* (NHL 95 PC's passing: not the Sega CD's; on in Recommended: traced 1:1, the */
    pv[2][CD_PASSING] = 1;                                                     /*  pad's passing as the cartridge's but for its speed, hop and sound) */
    pv[1][CD_ONETIMER] = 0;                                                    /* (NHL 95 PC's one-timer: not the Sega CD's; off in Recommended: it changes the 94 */
                                                                               /*  pad, A no longer the one-timer pass but the PC's line change) */
    pv[1][CD_BENCHFALL] = 0;                                                   /* (NHL 95 PC's bench fall: not the Sega CD's; the PC's in Recommended, Abdul's A / D / random) */
    pv[2][CD_BENCHFALL] = 1;
    pv[1][CD_CUP] = 0;                                                         /* (NHL 95 PC's Stanley Cup presentation: not the Sega CD's; on in Recommended) */
    pv[2][CD_CUP] = 1;
    pv[1][CD_CELEBRATE] = 0;                                                   /* (NHL 95 PC's celebration with the puck: not the Sega CD's; on in Recommended, Abdul 2026-11-30: stuck after the horn with the puck) */
    pv[2][CD_CELEBRATE] = 1;
    pv[1][CD_SKIP] = 0;                                                        /* (NHL 95 PC's skip between plays: not the Sega CD's; on in Recommended, Abdul 2026-11-30) */
    pv[2][CD_SKIP] = 1;
    pv[1][CD_PCLINES] = 0;                                                     /* (NHL 95 PC's lines: not the Sega CD's; off in Recommended until Abdul tries them) */
    pv[1][CD_TICKER] = 0;                                                      /* (pregame highlights: not the Sega CD's; off in Recommended too, it changes the other games' scores) */
    pv[1][CD_FIGHT] = 0;                                                       /* (NHL 93's fights: not the Sega CD's; off in Recommended too until tried) */
    pv[1][CD_HATS] = 0;                                                        /* (the SNES's: not the Sega CD's) */
    pv[1][CD_PCSIREN] = pv[1][CD_PCHORN] = 0;                                  /* (the PC games' sounds: not the Sega CD's) */
    pv[2][CD_PCSIREN] = pv[2][CD_PCHORN] = 1;                                  /* (on in Recommended; they do nothing without 95 PC's files) */
    pv[1][CD_PCANTHEM] = 0;                                                    /* (the PC games' presentation: not the Sega CD's) */
    pv[2][CD_PCANTHEM] = 1;
    pv[1][CD_PCLOGO] = 0;                                                      /* (the PC games' look: not the Sega CD's) */
    pv[2][CD_PCLOGO] = 3;                                                      /* (Realistic: the roster set's own centre ice; the cartridge's crest where it has none) */
    pv[1][CD_PCREF] = 0;                                                       /* (the PC games' look: not the Sega CD's) */
    pv[2][CD_PCREF] = 1;
    pv[1][CD_SFXALL] = 0;                                                      /* (the Sound limit: the cartridge's in Cartridge and Sega CD, all sounds in Recommended) */
    pv[2][CD_SFXALL] = 1;
    pv[1][CD_FIGHTCHEAT] = 0;                                                  /* (the debug aid: off in every preset) */
    pv[0][CD_DEBUGPER] = pv[1][CD_DEBUGPER] = pv[2][CD_DEBUGPER] = 0;
    pv[1][CD_PCREFPHYS] = 0;                                                   /* (the PC games' look: not the Sega CD's) */
    pv[2][CD_PCREFPHYS] = 1;                                                   /* (visual only in Recommended: Full changes play) */
    pv[1][CD_PCSPR] = 0;                                                       /* (the PC games' look: not the Sega CD's; off in Recommended until tried) */
    pv[2][CD_HATS] = 1;                                                        /* (on in Recommended; it does nothing without the SNES ROM) */
    pv[1][CD_WHITEICE] = 0;                                                    /* (the PC games' look: not the Sega CD's; off in Recommended too, it is a taste) */
    pv[0][CD_BENCHFLOOR] = pv[1][CD_BENCHFLOOR] = 0; pv[2][CD_BENCHFLOOR] = 1;   /* (NHL 95 PC's grey floors: the Genesis's in Cartridge and Sega CD, the PC's in Recommended, Abdul) */
    pv[2][CD_ANNOUNCER] = 1;                                                  /* (on in Recommended; it does nothing without 95 PC's files) */
    pv[0][CD_VOICECLIPS] = pv[1][CD_VOICECLIPS] = 0; pv[2][CD_VOICECLIPS] = 1;   /* (the new voice clips: on in Recommended, Abdul; off as the cartridge and the disc are) */
    pv[2][CD_PCPHOTOS] = 1;
    pv[0][CD_PCBOARD] = pv[1][CD_PCBOARD] = 0; pv[2][CD_PCBOARD] = 1;         /* (NHL 95 PC's overlays: on in Recommended; they do nothing without its disc image) */
    pv[0][CD_PCCLOCK] = pv[1][CD_PCCLOCK] = 0; pv[2][CD_PCCLOCK] = 1;
    pv[0][CD_PCPOPUP] = pv[1][CD_PCPOPUP] = 0; pv[2][CD_PCPOPUP] = 1;
    pv[0][CD_PCSCORE] = pv[1][CD_PCSCORE] = pv[2][CD_PCSCORE] = 0;   /* (two lines, as the cartridge's box: NHL 92 in none, Recommended's scoreboard being NHL 95 PC's) */
    pv[1][CD_ALTJERSEY] = 0;                                                   /* (not the disc's; on in Recommended: it changes nothing until a jersey is picked) */
    pv[2][CD_ALTJERSEY] = 1;
    pv[0][CD_FULLLOGOS] = pv[1][CD_FULLLOGOS] = 0; pv[2][CD_FULLLOGOS] = 1;
    pv[0][CD_CLASSICJERSEY] = pv[1][CD_CLASSICJERSEY] = 0; pv[2][CD_CLASSICJERSEY] = 1;   /* (the games' own jerseys in Cartridge and Sega CD; the edits in Recommended) */
    pv[0][CD_ICETEXT] = pv[1][CD_ICETEXT] = 0; pv[2][CD_ICETEXT] = 1;         /* (the arena's name and the season's red line in Recommended) */
    pv[0][CD_ICELINE] = pv[1][CD_ICELINE] = 0; pv[2][CD_ICELINE] = 1;   /* (the game's own logos in Cartridge and Sega CD; full colour in Recommended) */
    pv[0][CD_OLYMPICS] = pv[1][CD_OLYMPICS] = pv[2][CD_OLYMPICS] = 0;          /* (a choice of team, not a look: off until one is picked) */
    pv[1][CD_WIDESCREEN] = 0;                                                  /* (16:9 in Recommended; the cartridge's and the disc's 4:3) */
    pv[2][CD_WIDESCREEN] = 1;
    pv[0][CD_ROSTERS] = pv[2][CD_ROSTERS] = 0; pv[1][CD_ROSTERS] = 1;          /* (the cartridge's rosters but in Sega CD, the disc's) */
    pv[0][CD_ROSTERMENU] = pv[1][CD_ROSTERMENU] = 0; pv[2][CD_ROSTERMENU] = 1;  /* (Abdul: on in Recommended only; the originals' menus as they were) */
    static const int disc_look[] = { CD_VOICE, CD_SCREENS, CD_TITLE, CD_INTRO, CD_SFX, CD_PHOTOS, CD_CAREER };
    for (size_t k = 0; k < sizeof disc_look / sizeof *disc_look; k++) pv[2][disc_look[k]] = 1;
    pv[0][CD_CROWD] = pv[2][CD_CROWD] = 1; pv[1][CD_CROWD] = 0;                 /* (the cartridge's bed: on in Cartridge and Recommended, off on the Sega CD) */
    pv[0][CD_CROWD_CD] = 0; pv[1][CD_CROWD_CD] = 1; pv[2][CD_CROWD_CD] = 1;     /* (the disc's: on in Sega CD and Recommended) */
    for (int p = 0; p < 3; p++) { pv[p][CD_CROWD_CARTVOL] = pv[p][CD_CROWD_CDVOL] = pv[p][CD_CROWD_PCVOL] = CROWD_VOL_100; pv[p][CD_CROWD_PC] = 0; pv[p][CD_CROWD_REACT] = 0; pv[p][CD_MUSIC_TIMING] = 0; pv[p][CD_PCSFX] = 0; }
    pv[0][CD_ORGAN] = 0; pv[1][CD_ORGAN] = pv[2][CD_ORGAN] = 1;              /* (the organ: the cartridge's in Cartridge, the disc's in Sega CD and Recommended) */   /* (100%; the PC's off in all, its reactions the cartridge's, the organ at the cartridge's moments) */
    pv[2][CD_DEDITHER] = OB_POSTFX_LIVE;                                       /* (the movie without the dither) */
    pv[2][CD_MOVIELOOK] = 1;                                                   /* (its own look: soft CRT unless changed on Scaling (Movie)) */
    for (int k = 0; k < CD_ROWS; k++) if (!strcmp(cd_rows[k].key, "cd_clear_shots")) pv[2][k] = 1;   /* (the one fix) */
    static const ob_game_preset presets[3] = { { "Recommended", pv[2] }, { "Cartridge", pv[0] }, { "Sega CD", pv[1] } };
    /* the page's rows by what they change (Abdul: 'group similar game options together'), each group headed; the rows keep their
     * places in cd_opts (the ini keys, the presets, online play) */
    static const char *const group_names[8] = { "Rosters", "Gameplay", "Referee", "Players and rink", "Scoreboard and presentation",
                                               "Sound", "Sega CD", "Debug" };
    static const struct { int row, group; } layout[] = {
        { CD_ROSTERS, 0 }, { CD_ROSTERMENU, 0 }, { CD_ALTJERSEY, 0 }, { CD_CLASSICJERSEY, 0 }, { CD_PCLINES, 0 }, { CD_OLYMPICS, 0 },
        { CD_HOLD, 1 }, { CD_SKIP, 1 }, { CD_PASSING, 1 }, { CD_ONETIMER, 1 }, { CD_FACEOFF, 1 }, { CD_FAKESHOT, 1 }, { CD_FAKESHOT + 1, 1 },
        { CD_FAKESHOT + 2, 1 }, { CD_GOALIE, 1 }, { CD_PCTIMING, 1 }, { CD_BENCHFALL, 1 }, { CD_PENALTIES, 1 }, { CD_FIGHT, 1 },
        { CD_FIGHTRATE, 1 },
        { CD_PCREF, 2 }, { CD_PCREFPHYS, 2 }, { CD_PENCALL, 2 },
        { CD_PCSPR, 3 }, { CD_WIDESCREEN, 3 }, { CD_WHITEICE, 3 }, { CD_BENCHFLOOR, 3 }, { CD_FULLLOGOS, 3 }, { CD_PCLOGO, 3 },
        { CD_ICETEXT, 3 }, { CD_ICELINE, 3 }, { CD_HATS, 3 },
        { CD_PCCLOCK, 4 }, { CD_PCSCORE, 4 }, { CD_PCBOARD, 4 }, { CD_PCPOPUP, 4 }, { CD_TICKER, 4 }, { CD_STARS, 4 }, { CD_CUP, 4 }, { CD_CELEBRATE, 4 },
        { CD_PCPHOTOS, 4 },
        { CD_MUSIC, 5 }, { CD_ORGAN, 5 }, { CD_MUSIC_TIMING, 5 }, { CD_PCANTHEM, 5 }, { CD_SFX, 5 }, { CD_SFXALL, 5 }, { CD_PCSIREN, 5 },
        { CD_PCHORN, 5 }, { CD_ANNOUNCER, 5 }, { CD_ANNOUNCE, 5 }, { CD_VOICECLIPS, 5 }, { CD_VOICE, 5 }, { CD_CROWD, 5 },
        { CD_CROWD_CARTVOL, 5 }, { CD_CROWD_CD, 5 }, { CD_CROWD_CDVOL, 5 }, { CD_CROWD_PC, 5 }, { CD_CROWD_PCVOL, 5 }, { CD_CROWD_REACT, 5 },
        { 0, 6 }, { 1, 6 }, { 2, 6 }, { 3, 6 }, { 4, 6 }, { 5, 6 }, { 6, 6 }, { 7, 6 }, { 8, 6 },   /* (the Sega CD's rules: cd_rows' first) */
        { CD_SCREENS, 6 }, { CD_TITLE, 6 }, { CD_INTRO, 6 }, { CD_DEDITHER, 6 }, { CD_SMOOTH, 6 }, { CD_COLOUR, 6 }, { CD_SPLIT, 6 },
        { CD_MOVIELOOK, 6 }, { CD_PHOTOS, 6 }, { CD_CAREER, 6 },
        { CD_FIGHTCHEAT, 7 }, { CD_DEBUGPER, 7 },
    };
    static int order[CD_OPTS];
    int norder = 0;
    for (int k = 0; k < (int)(sizeof layout / sizeof layout[0]) && norder < CD_OPTS; k++) {
        order[norder++] = layout[k].row;
        cd_opts[layout[k].row].group = layout[k].group;
    }
    ob_game_set_order(order, norder);
    ob_game_set_group_names(group_names, 8);
    ob_game_ops ops = { NULL, cd_opts, CD_OPTS, cd_changed, NULL, presets, 3 };
    page_setting_up = 1;
    ob_game_set_ops(&host, &ops);
    page_setting_up = 0;
}

static void shell_controllers(void) { ob_pads_setup_open(-1); }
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

/* ---- alternate jerseys (the Game page's "Alternate jerseys"): each team's choice on the select-sides screen, its usual jersey
 * first, then the roster set's alternates (colours.csv alt1 ...), then its other one (the home team's away colours, the
 * visitors' home). setplayercolors loads the chosen one (jersey_colours_hook): the picture's only, nothing the game plays by */
static volatile int jersey_team[2] = { -1, -1 }, jersey_pick[2];   /* by side: 0 the home team, 1 the visitors (setplayercolors' away) */
static const char *jersey_names[2][OB_SIDES_MAX_JERSEYS];
static char jersey_name_buf[2][OB_SIDES_MAX_JERSEYS][OB_SIDES_NAME + 1];

static int jerseys_of(int team, int away)            /* the team's choices on that side (names in jersey_names[away]) */
{
    int n = 0, alts = rosters_jerseys((uint16_t)team);
    if (alts > OB_SIDES_MAX_JERSEYS - 2) alts = OB_SIDES_MAX_JERSEYS - 2;
    jersey_names[away][n++] = away ? "Away" : "Home";
    for (int k = 0, plain = 0; k < alts; k++) {           /* (a special's own name, "Stadium Series"; the others Alternate, Alternate 2 ...) */
        const char *own = rosters_jersey_name((uint16_t)team, k);
        if (own) snprintf(jersey_name_buf[away][n], sizeof jersey_name_buf[away][n], "%s", own);
        else if (plain++ == 0) snprintf(jersey_name_buf[away][n], sizeof jersey_name_buf[away][n], "Alternate");
        else snprintf(jersey_name_buf[away][n], sizeof jersey_name_buf[away][n], "Alternate %d", plain);
        jersey_names[away][n] = jersey_name_buf[away][n];
        n++;
    }
    jersey_names[away][n++] = away ? "Home" : "Away";
    return n;
}

static int jersey_cli[2] = { -1, -1 };              /* --jerseys H,V (headless): each side's jersey as if picked on the select-sides screen */
void native_jerseys_cli(int home, int away) { jersey_cli[0] = home; jersey_cli[1] = away; jersey_colours_hook = jersey_colours; }

static void jersey_colours(uint16_t team, int away, uint16_t c[16])
{
    int k = jersey_cli[away & 1] >= 0 ? jersey_cli[away & 1] : jersey_pick[away & 1], alts = rosters_jerseys(team);
    if ((jersey_cli[away & 1] < 0 && jersey_team[away & 1] != team) || k <= 0) return;
    if (alts > OB_SIDES_MAX_JERSEYS - 2) alts = OB_SIDES_MAX_JERSEYS - 2;
    if (k <= alts) rosters_jersey(team, k - 1, c);
    else memcpy(c, rosters_team(team)->colours[!away], 16 * sizeof c[0]);   /* (its other jersey) */
}
int native_jersey_alt(int team, int side)
{
    int forced = jersey_cli[side & 1] >= 0, k = forced ? jersey_cli[side & 1] : jersey_pick[side & 1], alts = rosters_jerseys((uint16_t)team);
    if (alts > OB_SIDES_MAX_JERSEYS - 2) alts = OB_SIDES_MAX_JERSEYS - 2;
    return (forced || jersey_team[side & 1] == team) && k >= 1 && k <= alts ? k : 0;
}
int native_jersey_worn(int team, int side)
{
    int forced = jersey_cli[side & 1] >= 0, k = forced ? jersey_cli[side & 1] : jersey_pick[side & 1], alts = rosters_jerseys((uint16_t)team);
    if (alts > OB_SIDES_MAX_JERSEYS - 2) alts = OB_SIDES_MAX_JERSEYS - 2;
    if ((!forced && jersey_team[side & 1] != team) || k <= 0) return side & 1;
    return k <= alts ? 1 + k : !(side & 1);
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
    SDL_AtomicSet(&sides_teams_new, 1);
    jersey_team[0] = jersey_team[1] = -1;
    jersey_pick[0] = jersey_pick[1] = 0;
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
#define SIDES_FRAME 21                                  /* (the anthem's: SPAglide facing the viewer, as mods/hold.c lines them up) */
static void jersey_palette(int team, int away, int k, uint16_t c[16])
{
    int alts = rosters_jerseys((uint16_t)team);
    if (alts > OB_SIDES_MAX_JERSEYS - 2) alts = OB_SIDES_MAX_JERSEYS - 2;
    memcpy(c, rosters_team((uint16_t)team)->colours[away & 1], 16 * sizeof c[0]);
    if (k >= 1 && k <= alts) rosters_jersey((uint16_t)team, k - 1, c);
    else if (k > alts) memcpy(c, rosters_team((uint16_t)team)->colours[!(away & 1)], 16 * sizeof c[0]);
}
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
    jersey_palette(team, away, k, c);
    int alts = rosters_jerseys((uint16_t)team), which = k >= 1 && k <= alts ? 1 + k : k > alts ? !away : away;
    if (pcspr_skater(team, which, away, pic, sw, sh) < 0 && anthem_skater(c, pic, sw, sh) < 0 && cart_skater(c, pic, sw, sh) < 0) return;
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
 * each team's jerseys to choose (Alternate jerseys on) and the home team's second chosen */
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
    for (int t = 0; t < 2; t++) ob_sides_set_jerseys(&sd, t, jersey_names[!t], jerseys_of(sides_team[t], !t));   /* (as with Alternate jerseys on) */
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
    if (!find_rom(why, sizeof why)) {
        char msg[1400];
        snprintf(msg, sizeof msg, "No NHL '94 cartridge found: %s.\n\nPut your NHL '94 Genesis ROM beside the program (any name; .gen, .md, .bin or .smd).",
                 why[0] ? why : o->rom_hint ? o->rom_hint : "");
        fprintf(stderr, "%s\n", msg);
        if (profile != OB_PROFILE_HANDHELD) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NHL '94", msg, NULL);
        return 1;
    }
    ob_pads_init(&(ob_pads_cfg){ .players = MDRT_PADS, .n = BUTTONS, .b = buttons, .start = 7, .src_w = 320, .src_h = 224,
                                 .get = pads_get, .set = pads_set, .save = settings_write,
                                 .team_name = { "Away", "Home" }, .skin = &sides_skin, .mouse_btn = { 6, 7, 5 } });   /* the mouse: left B, right C, middle A */
    F.adaptor = ob_pads_extra() ? MDRT_ADAPTOR_EA4WAY : MDRT_ADAPTOR_NONE;
    options_from_settings();
    settings_write();
    ob_host_init(&host, OB_PORT_GENESIS, profile);
    ob_host_load_ini_beside(&host, "overbar.ini");   /* the Overbar settings stay set between runs */
    rules_widescreen(host.widescreen);
    options_ui_init(o, F.opt_values, F.set, user, settings_write);
    game_page_init();                                 /* (after overbar.ini: its game_ lines are kept until the rows are known) */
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
                                .draw_over = hook_draw_over, .quit = hook_quit, .esc_opens = 1, .event = hook_event,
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
    { extern uint8_t scout_b_back; scout_b_back = 1; }    /* (the scouting report: C the next matchup, B the one before) */
    test_aid_arm();
    while (!SDL_AtomicGet(&F.quit)) {
        test_aid_tick();
        if (native_net_window_poll()) restart_console(1);
        {   int v = SDL_AtomicSet(&roster_menu_req, 0);   /* (the setup menu's Rosters line: as the Game page's row, then straight back to the menu) */
            if (v > 0 && !F.session) { ob_game_set(&host, CD_ROSTERS, v - 1); cd_changed(NULL, CD_ROSTERS, v - 1); if (cd_restart) menuopts_setup_fast(1); }
        }
        if (cd_restart) { cd_restart = 0; if (!F.session) restart_console(0); else menuopts_setup_fast(0); }   /* (the Game page's roster set) */
        menuopts_rosters_line(rosters_menu_on && !native_net_on() && !F.session, rosters_menu_word, rosters_menu_change);
        ob_plat_pump();
        ob_pads_tick();
        if (SDL_AtomicSet(&screen_changed, 0)) ob_pads_mouse_fresh();
        { extern uint8_t setup_no_players; setup_no_players = (uint8_t)(!native_net_on() && !F.session && atoi(pads_get("sides.at_start", "1")));   /* (controller setup says who plays: no Players line) */ }
        if (SDL_AtomicGet(&sides_state) == 1) {
            ob_pads_sides_open();
            if (SDL_AtomicGet(&alt_jerseys))                  /* (each column's team: the visitors on the left, setplayercolors' away) */
                for (int t = 0; t < 2; t++) ob_sides_set_jerseys(ob_pads_sides(), t, jersey_names[!t], jerseys_of(sides_team[t], !t));
            SDL_AtomicSet(&sides_state, 2);
        } else if (SDL_AtomicGet(&sides_state) == 2 && !ob_pads_sides_active()) {
            for (int t = 0; t < 2; t++) {                     /* (the jerseys chosen, for setplayercolors) */
                jersey_pick[!t] = SDL_AtomicGet(&alt_jerseys) ? ob_sides_jersey(ob_pads_sides(), t) : 0;
                jersey_team[!t] = sides_team[t];
            }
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
                if (!native_in_replay() && ((menu_ms && SDL_GetTicks() - menu_ms < 250u) || native_menu_waiting()) && !(play_ms && SDL_GetTicks() - play_ms < 250u) && native_menu_rows(rect, OB_MENU_ROWS, &n, &sel, &lr)) {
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
        ob_pads_mouse_steps(!opening);                        /* (moving the mouse is not a press on the logos and the title) */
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
                ob_pads_mouse_quiet(quiet || r);
            }
        }
        for (int p = 0; p < MDRT_PADS; p++) {
            int src = seat_n ? (p < seat_n ? seat_pad[p] : -1) : p;       /* (after the select-sides screen the pads are the seated players') */
            SDL_AtomicSet(&F.buttons[p], src >= 0 ? (int)ob_pads_read(src) : 0);
        }
        if (!in_play) {      /* in the menus any seated device (the keyboard too) drives the game's first pad, wherever the seating put it */
            int any = 0;
            for (int p = 0; p < 4 && p < MDRT_PADS; p++) if (ob_pads_seated(p) && p != ob_pads_mouse_player()) any |= (int)ob_pads_read(p);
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
        segacd_movie_pause(hold_state && !(segacd_movie_playing() && !hold_other));   /* (the movie is a full-window screen itself: only something over it pauses it) */
        intro_tick();
        segacd_career_tick(F.dev, F.rate, SDL_AtomicGet(&cd_dedither));
        cd_no_disc();
        pa_no_file();
        vc_no_file();
        hats_no_file();
        pcspr_no_file();
        pcsfx_no_file();
        pcsfx_no_progs();
        pcsong_no_file();
        pc_no_files();
        hold_other = ob_pads_setup_active() || (ob_pads_sides_active() && !SDL_AtomicGet(&sides_state)) || options_ui_active() || host.overlay_open;   /* (the sides screen a new game asked for: the game waits on it itself, its song playing on) */
        hold_state = hold_other || ob_screen_up();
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
