/* NHL 95 PC's goal siren and end of period horn (the Game page's "PC goal siren" and "PC end of period horn").
 *
 * The PC game's sound effects are programs of a patch map: the goal siren is sound $9C (program 156, the 7 second
 * Sound Blaster sample 564913A7) and the horn at the end of a period $90/$91 (the digital part, sample 1AB7BA4B, 2.6 s),
 * both signed 8-bit mono at 11025 Hz in PCFF001.DIG (the container is documented in NHL94PC docs/SFX_FORMAT.md). The
 * player's own file, found beside the program (loose, or on the NHL 95 PC disc image), never shipped. With a row on, this
 * plays in place of the cartridge's own siren or horn: the cartridge's still plays in the game (its sound RAM, the Z80's), and
 * only its notes are kept from the chips (pcsfx_mutes, from native/segacd.c's filter). It only changes the sound; the game is
 * unchanged (states, replays and online play are the same). The announcer's wait for the siren (RULE_ANNOUNCE 2) is the
 * game's own: RULE_SIREN, the PC siren's fixed length (mods/hold.c), which the row sets from the file the host has.
 *
 * The Sound effects row plays NHL 95 PC's other effects the same way (PCFF001.PAT's programs; "NHL 95 PC's sound effects" below). */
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
#include "pcspr.h"
#include "../mods/pccoord.h"                  /* (cart_pc_speed: a cartridge speed in the PC's units) */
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
    /* the PC sound effects row (see "NHL 95 PC's sound effects" below) */
    SDL_atomic_t sfx_on, progs;                          /* the row; 1 when PCFF001.PAT and PCFF001.TIM were read from the disc image */
    struct prog { int16_t *pcm; long len; int rate, transpose, prio, vol; } prog[256];   /* (bank 1 programs: the Sound Blaster's samples) */
    struct voice { int prog; double at; unsigned age; } v[4];   /* (under lock) the Sound Blaster's four MIDI voices */
    unsigned age;
    uint8_t take[0x30];                                  /* (the game's thread) the cartridge's effects played in place of, as each last started */
    int pend, pend_take, last_id, last_take;             /* (the game's thread) the site's choice for the cartridge's next sound */
    int ltack, lastimpact;                               /* 95 PC's newcheck toggle and checkcx's last impact */
    int frame_pc;                                        /* the last PC sound of this game frame (for its replay frame: 95 PC's lastsfx) */
    struct rec { int16_t pc, cart; uint8_t take, used; } rec[512];   /* the replay frames' sounds (ReplayFrame's 458) */
    int rep_take;
    uint16_t lastframe[12];                              /* the skaters' frames (updateanim's frame change: the skates' B3h) */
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
        free(S.pcm[s]);                                   /* (a disc tried before, without the programs) */
        S.pcm[s] = p;
        S.len[s] = (long)(end - off);
    }
    return 1;
}

/* the containers of PCFF001.DIG and PCFF001.TIM (NHL94PC docs/SFX_FORMAT.md): a u16 count at 4, the 4 byte ids from 6, then the
 * u32 offsets, the items after them. The item with this id: its start, and where it ends (the next item's start) */
static int item(const uint8_t *d, long n, const uint8_t *id, long *from, long *to)
{
    if (n < 6) return 0;
    unsigned count = (unsigned)(d[4] | d[5] << 8);
    long base = 6 + 8L * count;
    if (!count || base > n) return 0;
    for (unsigned i = 0; i < count; i++) {
        if (memcmp(d + 6 + 4 * i, id, 4)) continue;
        const uint8_t *o = d + 6 + 4 * count + 4 * i;
        uint32_t off = (uint32_t)o[0] | (uint32_t)o[1] << 8 | (uint32_t)o[2] << 16 | (uint32_t)o[3] << 24, end = (uint32_t)(n - base);
        for (unsigned k = 0; k < count; k++) {
            const uint8_t *q = d + 6 + 4 * count + 4 * k;
            uint32_t e = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
            if (e > off && e < end) end = e;
        }
        if (off >= end) return 0;
        *from = base + (long)off;
        *to = base + (long)end;
        return 1;
    }
    return 0;
}

/* PCFF001.PAT's programs (2 bytes, then a record number a program, records of 20 bytes from 102h: [0] the bank, 1 the Sound
 * Blaster's samples, 0 FM; [1] the timbre; [7] the transpose, signed; [0Bh] the volume; [0Ch] the priority) and PCFF001.TIM's
 * timbres (32 bytes by the id 80h 1 0 timbre: [2] the sample's id in PCFF001.DIG, [12h] its rate, [14h] its length) */
static int parse_progs(const uint8_t *dig, long nd, const uint8_t *pat, long np, const uint8_t *tim, long nt)
{
    int n = 0;
    if (np < 0x102) return 0;
    for (int p = 0; p < 256; p++) {
        long r = 0x102 + 20L * pat[2 + p];
        if (r + 20 > np || pat[r] != 1) continue;
        const uint8_t key[4] = { 0x80, 1, 0, pat[r + 1] };
        long tf, tt, df, dt;
        if (!item(tim, nt, key, &tf, &tt) || tt - tf < 0x18 || !item(dig, nd, tim + tf + 2, &df, &dt)) continue;
        const uint8_t *t = tim + tf;
        long len = (long)((uint32_t)t[0x14] | (uint32_t)t[0x15] << 8 | (uint32_t)t[0x16] << 16 | (uint32_t)t[0x17] << 24);
        if (len > dt - df) len = dt - df;
        int rate = t[0x12] | t[0x13] << 8;
        if (len < 2 || !rate) continue;
        int16_t *pcm = malloc((size_t)len * sizeof *pcm);
        if (!pcm) continue;
        for (long k = 0; k < len; k++) pcm[k] = (int16_t)((int8_t)dig[df + k] * GAIN);
        S.prog[p] = (struct prog){ pcm, len, rate, (int8_t)pat[r + 7], pat[r + 0xC], pat[r + 0xB] };
        n++;
    }
    return n > 0;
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

/* dir's PCFF001.DIG, loose or on a disc image; progs: only one with the sound effects' programs (PCFF001.PAT and .TIM beside
 * it), so another game's disc or a loose DIG found first does not stand in for NHL 95 PC's */
static int find_in(const char *dir, int progs)
{
    static char list[LISTMAX][PATHMAX];
    int n = walk(dir, WALK_DEPTH, list, 0);
    for (int i = 0; i < n; i++)
        if (ieq(base_name(list[i]), "PCFF001.DIG")) {
            long size, np = 0, nt = 0;
            uint8_t *b = slurp(list[i], &size);
            int ok = b && parse(b, size);
            if (ok) {                                     /* (PCFF001.PAT and .TIM in the same folder) */
                char q[PATHMAX];
                size_t dl = strlen(list[i]) - strlen(base_name(list[i]));
                snprintf(q, sizeof q, "%.*sPCFF001.PAT", (int)dl, list[i]);
                uint8_t *pat = slurp(q, &np);
                snprintf(q, sizeof q, "%.*sPCFF001.TIM", (int)dl, list[i]);
                uint8_t *tim = slurp(q, &nt);
                if (pat && tim && parse_progs(b, size, pat, np, tim, nt)) SDL_AtomicSet(&S.progs, 1);
                free(pat);
                free(tim);
            }
            free(b);
            if (ok && (!progs || SDL_AtomicGet(&S.progs))) { fprintf(stderr, "PC siren and horn: %s\n", list[i]); return 1; }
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
                    if (ok) {                                 /* (the sound effects' programs: PCFF001.PAT and .TIM beside it on the disc) */
                        uint8_t *pat = NULL, *tim = NULL;
                        long np = 0, nt = 0;
                        for (int q = 0; ob_cd_file_name(cd, q); q++) {
                            const char *nm = base_name(ob_cd_file_name(cd, q));
                            if (ieq(nm, "PCFF001.PAT") && !pat) np = ob_cd_read_file(cd, ob_cd_file_name(cd, q), &pat);
                            else if (ieq(nm, "PCFF001.TIM") && !tim) nt = ob_cd_read_file(cd, ob_cd_file_name(cd, q), &tim);
                        }
                        if (pat && tim && np > 0 && nt > 0 && parse_progs(b, size, pat, np, tim, nt)) SDL_AtomicSet(&S.progs, 1);
                        free(pat);
                        free(tim);
                    }
                    free(b);
                    ob_cd_close(cd);
                    if (ok && (!progs || SDL_AtomicGet(&S.progs))) { fprintf(stderr, "PC siren and horn: %s\n", list[i]); return 1; }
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
    int ok = find_in((const char *)dir, 1) || find_in(".", 1) || find_in((const char *)dir, 0) || find_in(".", 0);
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
static int play_pc(int prog);
static void hook(int ev)
{
    int s = ev == SFX_GOAL ? GOAL : ev == SFX_HORN ? HORN : MINUTE;
    S.taken[s] = 0;
    if (ev == SFX_ONEMIN && announcer_active()) { S.taken[s] = 1; return; }   /* (95 PC: the announcer says it instead of the beep or horn) */
    if (ev == SFX_ONEMIN && (SDL_AtomicGet(&S.on[s]) || SDL_AtomicGet(&S.sfx_on)) && SDL_AtomicGet(&S.progs) && g.demoflag) {
        S.taken[s] = 1;                                   /* (95 PC's ClockTick: sfx 97h at 61 and 60 seconds, as the cartridge's beeps) */
        S.frame_pc = 0x97;
        if (pccrowd_new_frame()) play_pc(0x97);
        return;
    }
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
    static uint32_t ef[0x30], et[0x30];                   /* (the effects NHL 95 PC's play in place of: pcsfx_takes) */
    if (!et[0]) for (uint16_t k = 0; k < 0x30; k++) stream_of(k, &ef[k], &et[k]);
    if (SDL_AtomicGet(&S.sfx_on) && SDL_AtomicGet(&S.progs))
        for (int k = 0; k < 0x30; k++) if (S.take[k] && stream >= ef[k] && stream < et[k]) return 1;
    return 0;
}

/* ---- NHL 95 PC's sound effects (the Game page's "PC sound effects") ----
 *
 * The PC game's own effects in place of the cartridge's, each where 95 PC's code plays it (routine, address: sound):
 *   puckglue 56F5A: 9Bh, a take that is not a face off won (the cartridge's SFXpuckget 7)
 *   puckstick 57483: 99h, the stick deflect (SFXstdef 6)
 *   puckbody 56D06: a low puck (Zpos 8 or less) A3h; a high one A2h when its old speed squared is above 895440h and Zpos above 0Ch,
 *       else A3h; none while the player is in SPAcatch (SFXpuckbody 24h)
 *   puckgoalie 57096: 9Dh when |puckvy| is above BB8h, else A3h (SFXpuckbody 24h); its 7Dh / A1h is the crowd's (pccrowd.c)
 *   checkgoal 584AA: ACh off the post (SFXpost 25h); wallcollb 58B7F: AEh, the glass (SFXglass Eh)
 *   wallcoll 587D3, the puck moving into the boards at -400h or more across (after its >> 2): low (Zpos 0Ah or less) and loose,
 *       95h / 7Bh / ADh by (speed >> 10) + 4 mod 3 (2 / 1 / 0); high, AFh / A5h / A7h by randomd0(3) (SFXpuckwall 28h-2Bh);
 *       a skater at -1000h or more with impact 0Ah or more: B1h (SFXplayerwall 20h). Not on a goal net's hit (nethit)
 *   newcheck 58084(kind): kind 2 B1h first; then 93h when kind is not 0, lastimpact (checkcx's) above 20h and randomd0(2) 0, else
 *       B0h and B2h in turn (ltack). checkcx's is kind 0, FallDown's 2 into the boards or at the bench, else 1 (SFXcheck 1Ch-1Fh)
 *   doshot 57C0B: 99h without the puck (SFXshotwiff 5), else 9Ah when 3 - (passspeed >> 4) is above 0, else AAh (SFXshotbh 14h-17h,
 *       SFXshotfh 18h-1Bh); dopass: 99h when puckvz's high byte is 6 or more, else 98h (SFXpass 10h-13h)
 *   Stop4Pen 63543, assrefpenshot 52FB0: A4h, the whistle (SFXwhistle 3); updatepentime_ut_chk 639F9: 97h, each of the box's last
 *       five seconds and its door (SFXbeep1 / SFXbeep2); ClockTick 5DC10: 97h at 61 and 60 seconds (the cartridge's beeps)
 *   assfaceoffpl 4D528: 9Eh (9Fh team 1) at frame 16Ah / 16Fh on SPAcnt 7, the stick's clack (the cartridge has none)
 *   updateanim 5CAEF: B3h, a skate's stride, on a new frame 112h-14Eh every 4th, 207h-215h odd, 315h-32Ah every 3rd, 38Ah-3ADh every
 *       5th, and 36Fh 373h 377h 3BFh 3C3h 3CEh 3D1h (the cartridge's frames as the PC's: pcspr_pc_frame)
 *   ReplayStep: a replay frame's own sounds again (the PC's lastsfx kept in it)
 * The breakaway's beeps (SFXbeep1 / 2) and the puck in the air (SFXshotwiff 5 from checkpuckcoll) have none in 95 PC: they are not
 * heard. The PC's speeds are the cartridge's times 11h / 10h (its ticks, mods/pccoord.h). An effect is a program of PCFF001.PAT:
 * a digital one is a Sound Blaster sample (bank 1); the FM ones (90h's first part, 96h, ABh: the face off's whistle, the puck on the
 * ice) are not played and the cartridge's sound stays in their place. The Sound Blaster has four MIDI voices: a program playing
 * again starts again in its own voice, else a free one, else the lowest priority's (PAT [0Ch]) is taken. While the announcer
 * speaks none plays (95 PC's sfx: only 9Ch while PaSpeechBusy). The draws are the host's (pccrowd_rand), never the game's. */
static int pcv(int v) { return cart_pc_speed(v, g.PalMode); }

static int play_pc(int prog)
{
    if (prog < 0 || prog > 255 || !S.lock || !S.prog[prog].pcm || announcer_speaking()) return 0;
    SDL_LockMutex(S.lock);
    int k = -1;
    for (int i = 0; i < 4 && k < 0; i++) if (S.v[i].prog == prog) k = i;
    for (int i = 0; i < 4 && k < 0; i++) if (S.v[i].prog < 0) k = i;
    if (k < 0) {                                          /* (the lowest priority's voice; the oldest of them) */
        k = 0;
        for (int i = 1; i < 4; i++) {
            int a = S.prog[S.v[i].prog].prio, b = S.prog[S.v[k].prog].prio;
            if (a < b || (a == b && S.v[i].age < S.v[k].age)) k = i;
        }
    }
    S.v[k] = (struct voice){ prog, 0, ++S.age };
    SDL_UnlockMutex(S.lock);
    return 1;
}

/* a PC sound this game frame: kept for its replay frame, and heard the first time the frame is played (not a rollback's again) */
static int sfx_log(void) { static int l = -1; if (l < 0) l = SDL_getenv("PCSFX_LOG") != NULL; return l; }
static void pc_sound(int id)
{
    if (id < 0) return;
    if (sfx_log()) fprintf(stderr, "pcsfx: frame %ld sfx %Xh%s%s\n", native_frames(), id, pccrowd_new_frame() ? "" : " (again)", announcer_speaking() ? " (speech)" : "");
    S.frame_pc = id;
    if (pccrowd_new_frame()) play_pc(id);
}

static int board_low(int t) { int s = t % 3; return s == 2 ? 0x95 : s == 1 ? 0x7B : 0xAD; }

static int skate_frame(int f)
{
    return (f >= 0x112 && f <= 0x14E && !((f - 0x112) & 3)) || (f >= 0x207 && f <= 0x215 && (f & 1))
        || (f >= 0x315 && f <= 0x32A && !(f % 3)) || (f >= 0x38A && f <= 0x3AD && !((f - 0x38A) % 5))
        || f == 0x36F || f == 0x373 || f == 0x377 || f == 0x3BF || f == 0x3C3 || f == 0x3CE || f == 0x3D1;
}

static void site(int at, int cart, int a, int b, int c)
{
    if (at == PCS_START) {                                /* (the cartridge's effect starts: the site's choice, or its own) */
        int t = 0;
        if (S.pend == -2 || (S.pend >= 0 && cart == S.pend)) { t = S.pend_take; S.pend = -1; }
        if (cart >= 0 && cart < 0x30) S.take[cart] = (uint8_t)t;
        if (sfx_log() && SDL_AtomicGet(&S.sfx_on)) fprintf(stderr, "pcsfx: frame %ld cart %Xh%s\n", native_frames(), cart, t ? " muted" : "");
        S.last_id = cart;
        S.last_take = t;
        return;
    }
    if (!g.demoflag || !SDL_AtomicGet(&S.sfx_on) || !SDL_AtomicGet(&S.progs)) {
        if (at == PCS_RECORD && a >= 0 && a < 512) S.rec[a].used = 0;
        return;
    }
    int pc = -1, take = 1;
    switch (at) {
    case PCS_PUCKGET: if (cart == 7) pc = 0x9B; else take = 0; break;   /* (a face off won: the crowd's, no sound) */
    case PCS_STDEF: pc = 0x99; break;
    case PCS_PUCKBODY: {
        int z = (int16_t)(a & 0xFFFF), xv = pcv((int16_t)b), yv = pcv((int16_t)c);
        if (z <= 8) pc = 0xA3;
        else pc = xv * xv + yv * yv > 0x895440 && z > 0xC ? 0xA2 : 0xA3;
        if (a >> 16 & 1) pc = -1;                         /* (SPAcatch) */
        break;
    }
    case PCS_GOALIE: { int v = pcv((int16_t)a); pc = (v < 0 ? -v : v) > 0xBB8 ? 0x9D : 0xA3; break; }
    case PCS_POST: pc = 0xAC; break;
    case PCS_GLASS: pc = 0xAE; break;
    case PCS_PUCKWALL: {
        int v = pcv((int16_t)a);
        if (v <= -0x400) {
            int t = (int16_t)(v >> 10) + 4;
            if (t < 0) t = 0;
            if ((uint16_t)b <= 0xA) pc = c ? board_low(t) : -1;
            else { unsigned r = pccrowd_rand(3); pc = r == 0 ? 0xAF : r == 1 ? 0xA5 : 0xA7; }
        }
        break;
    }
    case PCS_PLAYERWALL: if (c == 1 || (pcv((int16_t)a) <= -0x1000 && (int16_t)b >= 0xA)) pc = 0xB1; break;
    case PCS_IMPACT: S.lastimpact = (int16_t)a; if (sfx_log()) fprintf(stderr, "pcsfx: frame %ld site %d cart %d (%d %d %d) pc 0\n", native_frames(), at, cart, a, b, c); return;
    case PCS_CHECK:
        if (a == 2) pc_sound(0xB1);
        if (a && S.lastimpact > 0x20 && !pccrowd_rand(2)) pc = 0x93;
        else { S.ltack = S.ltack == 0; pc = S.ltack ? 0xB0 : 0xB2; }
        break;
    case PCS_SHOT: pc = (int16_t)(3 - ((uint16_t)a >> 4)) > 0 ? 0x9A : 0xAA; break;
    case PCS_WHIFF: pc = 0x99; break;
    case PCS_PASS: pc = a >= 6 ? 0x99 : 0x98; break;
    case PCS_WHISTLE: pc = 0xA4; break;
    case PCS_BOXDOOR: pc = 0x97; break;
    case PCS_BREAKAWAY: case PCS_PUCKAIR: break;          /* (none in 95 PC) */
    case PCS_FACEOFF: { int f = pcspr_pc_frame(a & 0x7FF); if ((f == 0x16A || f == 0x16F) && b == 7) pc = 0x9E + (c != 0); take = 0; break; }
    case PCS_RECORD:
        if (a >= 0 && a < 512) S.rec[a] = (struct rec){ (int16_t)S.frame_pc, (int16_t)b, (uint8_t)(b >= 0 && b == S.last_id && S.last_take), 1 };
        S.frame_pc = -1;
        return;
    case PCS_REPLAY:
        if (a >= 0 && a < 512) {
            const struct rec *r = &S.rec[a];
            S.rep_take = r->used && r->cart == cart ? r->take : 0;
            if (sfx_log() && r->used && (r->pc >= 0 || S.rep_take)) fprintf(stderr, "pcsfx: frame %ld replay frame %d sfx %Xh cart %d%s\n", native_frames(), a, r->pc < 0 ? 0 : r->pc, cart, S.rep_take ? " muted" : "");
            if (r->used && r->pc >= 0 && pccrowd_new_frame()) play_pc(r->pc);
        }
        S.pend = cart;
        S.pend_take = S.rep_take;
        return;
    default: return;
    }
    if (take && cart != -1) { S.pend = cart; S.pend_take = 1; }
    if (sfx_log() && (at != PCS_FACEOFF || pc >= 0)) fprintf(stderr, "pcsfx: frame %ld site %d cart %d (%d %d %d) pc %X%s\n", native_frames(), at, cart, a, b, c, pc < 0 ? 0 : pc, take ? " take" : "");
    pc_sound(pc);
}

/* each game frame (pccrowd.c's PCC_TICK): a site's choice is for its own frame; the skaters' new frames (updateanim's B3h) */
void pcsfx_tick(void)
{
    S.pend = -1;
    int on = g.demoflag && SDL_AtomicGet(&S.sfx_on) && SDL_AtomicGet(&S.progs);
    for (int i = 0; i < 12; i++) {
        uint16_t f = sortobj(i)->frame;
        if (f != S.lastframe[i] && on && skate_frame(pcspr_pc_frame(f & 0x7FF))) pc_sound(0xB3);
        S.lastframe[i] = f;
    }
}

int pcsfx_takes(int id) { return id >= 0 && id < 0x30 && SDL_AtomicGet(&S.sfx_on) && SDL_AtomicGet(&S.progs) && S.take[id]; }
void pcsfx_set_sfx(int on) { SDL_AtomicSet(&S.sfx_on, on ? 1 : 0); }
int pcsfx_sfx_found(void) { return SDL_AtomicGet(&S.searched) && SDL_AtomicGet(&S.progs); }

void pcsfx_start(void)
{
    SDL_AtomicSet(&S.crowd_vol, 100);
    pccrowd_start();
    static int started;
    if (started) return;
    started = 1;
    S.lock = SDL_CreateMutex();
    sfx_hook = hook;
    pcsfx_site_hook = site;
    S.pend = S.last_id = S.frame_pc = -1;
    for (int k = 0; k < 4; k++) S.v[k].prog = -1;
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
    if (prog >= 0 && prog < 256 && SDL_AtomicGet(&S.progs) && S.prog[prog].pcm) { S.frame_pc = prog; return play_pc(prog); }   /* (its rate and transpose: PCFF001.PAT) */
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
    for (int k = 0; k < 4; k++) S.v[k].prog = -1;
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
    /* the programs' voices: a digital program plays its sample at its timbre's rate, raised by its transpose (95 PC's SndHandleMidi
     * plays PlayPatch's note 24h two octaves up, 60, whose NotePitchTable step is 10000h; SbVoiceSetVolume adds the transpose to the
     * note), at its volume (7Fh: the volume tables are linear) */
    for (int k = 0; k < 4; k++) {
        struct voice *v = &S.v[k];
        if (v->prog < 0) continue;
        const struct prog *p = &S.prog[v->prog];
        double st = (double)p->rate * pow(2.0, p->transpose / 12.0) / rate;
        float gn = (float)p->vol / 127.0f;
        for (int i = 0; i < frames; i++) {
            long j = (long)v->at;
            if (j + 1 >= p->len) { v->prog = -1; break; }
            double frac = v->at - (double)j;
            float x0 = (float)(p->pcm[j] + (p->pcm[j + 1] - p->pcm[j]) * frac) * gn;
            for (int c = 0; c < 2; c++) {
                float x = x0 + out[2 * i + c];
                out[2 * i + c] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
            }
            v->at += st;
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
