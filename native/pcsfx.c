/* NHL 95 PC's goal siren and end of period horn (the Game page's "PC goal siren" and "PC end of period horn").
 *
 * The PC game's sound effects are programs of a patch map: the goal siren is sound $9C (program 156, the 7 second
 * Sound Blaster sample 564913A7) and the horn at the end of a period $90/$91 (the digital part, sample 1AB7BA4B, 2.6 s),
 * both signed 8-bit mono at 11025 Hz in PCFF001.DIG (the container is documented in NHL94PC docs/SFX_FORMAT.md). The
 * player's own file, found beside the program (loose, or on the NHL 95 PC disc image), never shipped. With a row on, this
 * plays in place of the cartridge's own siren or horn: the cartridge's still plays in the game (its sound RAM, the Z80's), and
 * only its notes are kept from the chips (pcsfx_mutes, from native/segacd.c's filter). It only changes the sound; the game is
 * unchanged (states, replays and online play are the same). The announcer's wait for the siren (RULE_ANNOUNCE 2) is the
 * game's own: RULE_SIREN, the PC siren's fixed length (mods/hold.c), which the row sets from the file the host has. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <math.h>
#include "game.h"
#include "native.h"
#include "pcsfx.h"
#include "announcer.h"
#include "pcsong.h"
#include "pccrowd.h"
#include "rules.h"
#include "rom.h"
#include "symbols_gen.h"
#include "overbar/cdimage.h"

#define RATE 11025
#define GAIN 90                              /* signed 8-bit to 16-bit */
#define WALK_DEPTH 3
#define PATHMAX 1024
#define LISTMAX 2048

enum { GOAL, HORN, MINUTE, CROWD8, CROWD7, BOO, OOH, STOPCHEER, NSND };   /* (CROWD8 / CROWD7: the crowd's looping timbres 16 and 28,
 * programs 7Dh and 7Eh; BOO, OOH, STOPCHEER: the crowd's programs A0h, A1h and A6h, bank 1 timbres 27, 24 and 13) */
#define NNEED 5                              /* (the samples a PCFF001.DIG must have; the rest are played when there) */
static const uint8_t sample_id[NSND][4] = { { 0x56, 0x49, 0x13, 0xA7 }, { 0x1A, 0xB7, 0xBA, 0x4B }, { 0x31, 0xB5, 0x3F, 0x4F },
                                            { 0x66, 0xE0, 0x4C, 0xE1 }, { 0x5E, 0x28, 0x97, 0xF5 },
                                            { 0x4D, 0x5C, 0xEB, 0xEE }, { 0x78, 0x68, 0xA9, 0xD2 }, { 0x6E, 0x0C, 0x8D, 0x06 } };   /* (PCFF001.PAT: programs 7Dh and 7Eh are
 * bank 1 timbres 10h and 1Ch, whose PCFF001.TIM records (32 bytes, the sample id at +2) name these: 15232 and 11457 bytes, looped
 * at 3856-9971 and 595-9041. Not timbres 8 and 24's 497B871B and 7868A9D2: the first is 7508 bytes, and its loop ran past its end
 * into whatever the heap held next, on Windows the rink announcer's clips ("twenty" again and again under the anthem's cheer).
 * Programs A0h, A1h and A6h: 4D5CEBEE 19840 bytes, 7868A9D2 17536 and 6E0C8D06 7446, none looped) */
static const long loop_a[NSND] = { 0, 0, 0, 3856, 595 }, loop_b[NSND] = { 0, 0, 0, 9971, 9041 };   /* (bytes: PCFF001.TIM) */

static struct {
    SDL_atomic_t on[NSND], found, searched;
    SDL_mutex *lock;
    int16_t *pcm[NSND];
    long len[NSND];
    int playing[NSND];
    double at[NSND];
    SDL_atomic_t crowd_on, crowd_vol;                   /* the Game page's row, its volume (percent) */
    int vol[2], bend[2], noteon[2];                     /* (under lock) the crowd's voices 8 and 7: MIDI volume, pitch bend, note on */
    int taken[NSND];                                     /* (the game's thread) the cartridge's sound this plays in place of: its notes kept from the chips */
    SDL_atomic_t fight;                                  /* 1: a fight's cheer or boo (no PC equivalent): the cartridge's cheer and boo heard */
} S;

static int parse(const uint8_t *d, long n)
{
    if (n < 6) return 0;
    unsigned count = (unsigned)(d[4] | d[5] << 8);
    long base = 6 + 8L * count;
    if (!count || base > n) return 0;
    for (int s = 0; s < NSND; s++) {
        int idx = -1;
        for (unsigned i = 0; i < count; i++) if (!memcmp(d + 6 + 4 * i, sample_id[s], 4)) idx = (int)i;
        if (idx < 0) { if (s < NNEED) return 0; continue; }
        uint32_t off = (uint32_t)d[6 + 4 * count + 4 * idx] | (uint32_t)d[7 + 4 * count + 4 * idx] << 8 | (uint32_t)d[8 + 4 * count + 4 * idx] << 16 | (uint32_t)d[9 + 4 * count + 4 * idx] << 24;
        uint32_t end = (uint32_t)(n - base);                  /* an item runs to the next offset */
        for (unsigned i = 0; i < count; i++) {
            uint32_t o = (uint32_t)d[6 + 4 * count + 4 * i] | (uint32_t)d[7 + 4 * count + 4 * i] << 8 | (uint32_t)d[8 + 4 * count + 4 * i] << 16 | (uint32_t)d[9 + 4 * count + 4 * i] << 24;
            if (o > off && o != 0xFFFFFFFFu && o < end) end = o;
        }
        if (off >= end || base + (long)end > n) { if (s < NNEED) return 0; continue; }
        int16_t *p = malloc((size_t)(end - off) * sizeof *p);
        if (!p) return 0;
        for (long k = 0; k < (long)(end - off); k++) p[k] = (int16_t)((int8_t)d[base + off + k] * GAIN);
        S.pcm[s] = p;
        S.len[s] = (long)(end - off);
    }
    return 1;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}
static const char *base_name(const char *p)
{
    const char *q = p;
    for (; *p; p++) if (*p == '/' || *p == '\\') q = p + 1;
    return q;
}
static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static long file_len(const char *p) { struct stat st; return stat(p, &st) == 0 ? (long)st.st_size : -1; }
static int ends(const char *s, const char *e)
{
    size_t a = strlen(s), b = strlen(e);
    return a >= b && ieq(s + a - b, e);
}
static int walk(const char *dir, int depth, char (*list)[PATHMAX], int n)
{
    /* a folder's own files first, then its folders (never the build's obj): a big folder must not use up the list before the disc image */
    for (int pass = 0; pass < 2; pass++) {
        DIR *d = opendir(dir);
        struct dirent *e;
        if (!d) return n;
        while ((e = readdir(d)) && n < LISTMAX) {
            char p[PATHMAX];
            if (e->d_name[0] == '.') continue;
            snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
            if (is_dir(p)) {
                if (pass == 1 && depth > 0 && strcmp(e->d_name, "obj")) n = walk(p, depth - 1, list, n);
            } else if (pass == 0) snprintf(list[n++], PATHMAX, "%s", p);
        }
        closedir(d);
    }
    return n;
}
static uint8_t *slurp(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    long n = file_len(path);
    uint8_t *b = n > 0 && n < 64L << 20 ? malloc((size_t)n) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *size = b ? n : 0;
    return b;
}

static int find_in(const char *dir)
{
    static char list[LISTMAX][PATHMAX];
    int n = walk(dir, WALK_DEPTH, list, 0);
    for (int i = 0; i < n; i++)
        if (ieq(base_name(list[i]), "PCFF001.DIG")) {
            long size;
            uint8_t *b = slurp(list[i], &size);
            int ok = b && parse(b, size);
            free(b);
            if (ok) { fprintf(stderr, "PC siren and horn: %s\n", list[i]); return 1; }
        }
    static const char *const kinds[3][5] = { { ".cue" }, { ".ccd" }, { ".iso", ".bin", ".img", ".mdf", ".raw" } };
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < n; i++) {
            int match = 0;
            for (int e = 0; e < 5 && kinds[k][e]; e++) match |= ends(list[i], kinds[k][e]);
            if (!match || (k == 2 && file_len(list[i]) < 16L * 2048)) continue;
            ob_cd *cd = ob_cd_open(list[i], NULL, 0);
            if (!cd) continue;
            for (int f = 0; ob_cd_file_name(cd, f); f++)
                if (ieq(base_name(ob_cd_file_name(cd, f)), "PCFF001.DIG")) {
                    uint8_t *b;
                    long size = ob_cd_read_file(cd, ob_cd_file_name(cd, f), &b);
                    int ok = size > 0 && parse(b, size);
                    free(b);
                    ob_cd_close(cd);
                    if (ok) { fprintf(stderr, "PC siren and horn: %s\n", list[i]); return 1; }
                    cd = NULL;
                    break;
                }
            if (cd) ob_cd_close(cd);
        }
    return 0;
}

static int finder(void *dir)
{
    if (SDL_AtomicGet(&S.searched)) { SDL_free(dir); return 0; }
    int ok = find_in((const char *)dir) || find_in(".");
    if (!ok) fprintf(stderr, "PC siren and horn: no NHL 95 PC disc image found beside the program\n");
    SDL_MemoryBarrierRelease();
    SDL_AtomicSet(&S.found, ok);
    SDL_AtomicSet(&S.searched, 1);
    SDL_free(dir);
    return 0;
}

int pcsfx_load_file(const char *path)
{
    long size;
    uint8_t *b = slurp(path, &size);
    int ok = b && parse(b, size);
    free(b);
    SDL_AtomicSet(&S.found, ok);
    SDL_AtomicSet(&S.searched, 1);
    return ok;
}

/* the game's siren, horn or one minute beep is about to start (src/sound.c sfx_hook, the game's thread): this plays its own in
 * place of the cartridge's when its row is on (the cartridge's sound plays in the game all the same; pcsfx_mutes keeps it quiet) */
static void hook(int ev)
{
    int s = ev == SFX_GOAL ? GOAL : ev == SFX_HORN ? HORN : MINUTE;
    S.taken[s] = 0;
    if (ev == SFX_ONEMIN && announcer_active()) { S.taken[s] = 1; return; }   /* (95 PC: the announcer says it instead of the beep or horn) */
    if (!SDL_AtomicGet(&S.on[s]) || !SDL_AtomicGet(&S.found) || !g.demoflag) return;
    SDL_MemoryBarrierAcquire();
    SDL_LockMutex(S.lock);
    S.playing[s] = 1;
    S.at[s] = 0;
    SDL_UnlockMutex(S.lock);
    S.taken[s] = 1;
}

/* the cartridge's sound n's event stream: from its SoundStreamTable entry to the next stream's start */
static void stream_of(uint16_t n, uint32_t *from, uint32_t *to)
{
    *from = rd32(rom_ptr(SYM_SoundStreamTable + 4u * n));
    *to = 0xFFFFFFFFu;
    for (uint16_t k = 0; k <= 0x7A; k++) {
        uint32_t a = rd32(rom_ptr(SYM_SoundStreamTable + 4u * k));
        if (a > *from && a < *to) *to = a;
    }
}

int pcsfx_mutes(uint32_t stream)
{
    static const uint16_t cart[3] = { 0, SYM_SFXhorn, SYM_SFXbeep2 };   /* (SFXsiren, the horn, the one minute beep) */
    static uint32_t from[3], to[3];
    if (!from[0]) for (int s = 0; s < 3; s++) stream_of(cart[s], &from[s], &to[s]);
    for (int s = 0; s < 3; s++) if (S.taken[s] && stream >= from[s] && stream < to[s]) return 1;
    static uint32_t rf[3], rt[3];                         /* (the cheer, the boo, the groan: 95 PC's crowd plays its own) */
    if (!rf[0]) for (int s = 0; s < 3; s++) stream_of((uint16_t)(0xB + s), &rf[s], &rt[s]);
    if (pccrowd_reactions() && !SDL_AtomicGet(&S.fight)) for (int s = 0; s < 3; s++) if (stream >= rf[s] && stream < rt[s]) return 1;
    return 0;
}

void pcsfx_start(void)
{
    SDL_AtomicSet(&S.crowd_vol, 100);
    pccrowd_start();
    static int started;
    if (started) return;
    started = 1;
    S.lock = SDL_CreateMutex();
    sfx_hook = hook;
    char *base = SDL_GetBasePath();
    SDL_Thread *t = SDL_CreateThread(finder, "pcsfx", base ? SDL_strdup(base) : SDL_strdup("."));
    if (base) SDL_free(base);
    if (t) SDL_DetachThread(t);
}

void pcsfx_wait(void) { while (!SDL_AtomicGet(&S.searched)) SDL_Delay(5); }
int pcsfx_searched(void) { return SDL_AtomicGet(&S.searched); }
int pcsfx_found(void) { return SDL_AtomicGet(&S.searched) && SDL_AtomicGet(&S.found); }
void pcsfx_set_goal(int on) { SDL_AtomicSet(&S.on[GOAL], on ? 1 : 0); }
void pcsfx_set_horn(int on) { SDL_AtomicSet(&S.on[HORN], on ? 1 : 0); SDL_AtomicSet(&S.on[MINUTE], on ? 1 : 0); }   /* (and the one minute horn) */

void pcsfx_set_crowd(int on) { SDL_AtomicSet(&S.crowd_on, on ? 1 : 0); }
void pcsfx_set_crowd_vol(int pct) { SDL_AtomicSet(&S.crowd_vol, pct); }

int pcsfx_crowd_on(void) { return SDL_AtomicGet(&S.crowd_on); }
void pcsfx_react_mute(int on) { SDL_AtomicSet(&S.fight, on ? 0 : 1); }

/* the crowd's MIDI (native/pccrowd.c, 95 PC's Crowd_Noise): voice 8 or 7 (0 / 1 here) its volume (0-127; 0 with the note off)
 * and pitch bend (40h level), note: 1 a note on (its sample from the start) */
void pcsfx_crowd_midi(int voice, int vol, int bend, int note)
{
    if (!S.lock || voice < 0 || voice > 1) return;
    SDL_LockMutex(S.lock);
    S.vol[voice] = vol;
    S.bend[voice] = bend;
    if (note) S.noteon[voice] = 1;
    SDL_UnlockMutex(S.lock);
}

/* one of the crowd's programs (A0h the boo, A1h the groan, A6h the stoppage's cheer), from its start (95 PC's sfx); 0 none */
int pcsfx_play_prog(int prog)
{
    int s = prog == 0xA0 ? BOO : prog == 0xA1 ? OOH : prog == 0xA6 ? STOPCHEER : -1;
    if (s < 0 || !S.lock || !SDL_AtomicGet(&S.found) || !S.pcm[s]) return 0;
    SDL_LockMutex(S.lock);
    S.playing[s] = 1;
    S.at[s] = 0;
    SDL_UnlockMutex(S.lock);
    return 1;
}

void pcsfx_stop(void)
{
    if (!S.lock) return;
    SDL_LockMutex(S.lock);
    for (int s = 0; s < NSND; s++) S.playing[s] = 0;
    SDL_UnlockMutex(S.lock);
}

void pcsfx_mix(int16_t *out, int frames, unsigned rate)
{
    if (!S.lock || !rate || !SDL_AtomicGet(&S.found)) return;
    pccrowd_audio(frames, rate);                          /* (the crowd's fade when the rink is left: 95 PC's CrowdFadeOut) */
    SDL_LockMutex(S.lock);
    double step = (double)RATE / rate;
    for (int s = 0; s < NSND; s++) {
        if (!S.playing[s] || s == CROWD8 || s == CROWD7) continue;
        for (int i = 0; i < frames; i++) {
            long j = (long)S.at[s];
            if (j + 1 >= S.len[s]) { S.playing[s] = 0; break; }
            double frac = S.at[s] - (double)j;
            float v = (float)(S.pcm[s][j] + (S.pcm[s][j + 1] - S.pcm[s][j]) * frac);
            for (int c = 0; c < 2; c++) {
                float x = v + out[2 * i + c];
                out[2 * i + c] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
            }
            S.at[s] += step;
        }
    }
    /* the crowd bed: 95 PC's voices 8 (program 7Dh) and 7 (7Eh), at their MIDI volume of 127 (the note's velocity is 127) and
     * their pitch bend (40h level; two semitones either way), each looped between its timbre's loop points once its attack is
     * played. A note on starts its sample again; volume 0 is the note off */
    float vol = (float)SDL_AtomicGet(&S.crowd_vol) / 100.0f;
    for (int k = 0; k < 2; k++) {
        int s = k ? CROWD7 : CROWD8;
        if (S.noteon[k]) { S.noteon[k] = 0; S.at[s] = 0; }
        if (!S.pcm[s] || S.vol[k] <= 0) continue;
        float gn = (float)S.vol[k] / 127.0f * vol;
        double bs = step * pow(2.0, (S.bend[k] - 0x40) / 64.0 * 2.0 / 12.0);
        long lb = loop_b[s] < S.len[s] ? loop_b[s] : S.len[s], la = loop_a[s] < lb - 1 ? loop_a[s] : 0;   /* (never past the sample) */
        for (int i = 0; i < frames; i++) {
            long j = (long)S.at[s];
            if (j + 1 >= lb) { S.at[s] -= (double)(lb - la); j = (long)S.at[s]; if (j < 0 || j + 1 >= lb) { S.at[s] = (double)la; j = la; } }
            double frac = S.at[s] - (double)j;
            float v = (float)(S.pcm[s][j] + (S.pcm[s][j + 1] - S.pcm[s][j]) * frac) * gn;
            for (int c = 0; c < 2; c++) {
                float x = v + out[2 * i + c];
                out[2 * i + c] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
            }
            S.at[s] += bs;
        }
    }
    SDL_UnlockMutex(S.lock);
}
