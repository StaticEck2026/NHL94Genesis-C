/* NHL 95 PC's crowd (the Game page's "PC crowd bed" and "Crowd reactions"), traced from its code routine by routine
 * (NHL95PC src; the addresses are HOCKEY.EXE's):
 *
 *   Crowdlevel     the crowd's level. 95 PC's own moments raise it (FallDown 562DB, setInjuryType 55E72, ChkShotStat 55D28,
 *                  checkgoal 584AA, wallcollb 58B7F, puckglue 56F5A, puckgoalie 57096, assgoalie 4B774, Goal 5AB36,
 *                  AddPenalty2 62D80, SetupPenaltyShot 63F72, the end of a game in findpc.c, sfx 59884's program 7Dh: +500),
 *                  PostPenaltyEvent 624B9 holds it to 190h, StartPer clears it from the second period on, the anthem's end
 *                  (assintroline 484DA) sets 320h, and DecayCrowdLevel 615A2 (each game frame, from periodicevents 5C302) eases
 *                  it down: 3 a frame over 2BCh, 4 over 15Eh, else 1, at 0 now and then (1 in 16) a random 0-1Fh.
 *   Crowd_Noise    594CD, each pass of the game loop (Gameloop 1167B) with the frames it ran: crowdsmooth follows Crowdlevel
 *                  by at most 30 a frame; voice 8 (program 7Dh) is 0 under 200h, (s - 200h) / 10 to 390h, then (s - 390h) / 4
 *                  + 28h (at most 7Fh), started (note 24h, pitch bend 40h) when it leaves 0 and stopped at 0, its pitch bend
 *                  40h - random 0-5 at 7Fh; voice 7 (7Eh) s / 12 + 0Ah (0Ah to 7Fh), never stopped in play, pitch bend
 *                  its volume / 3 + 20h, + random 0-5 at its floor.
 *   updatecrowdf   5C248, once a second: with the clock stopped and Crowdlevel over 258h, 1 in max((3E8h - level) / 4, 25)
 *                  sfx A6h (a cheer), the same for sfx 96h.
 *   CrowdFadeOut   597E3 (the rink left: the desk, a replay, the intermission): Crowdlevel down 50 a tick (100 Hz) with
 *                  Crowd_Noise(2), then CrowdNoiseOff 59748 (both voices off) and the level put back.
 *   CrowdNoiseReset 59863 (a new game): crowdsmooth and both voices' volumes 0.
 *   sfx            59884: while the announcer speaks (PaSpeechBusy) none of these play; 7Dh is no sound but Crowdlevel +500
 *                  (95 PC's "cheer"), A0h the boo, A1h the groan, A6h the stoppage's cheer.
 *
 * The cartridge's own crowd (Crowdlevel, its PSG noise, its cheer Bh, boo Ch and groan Dh) is the game's and is never touched.
 * Here the PC's level is kept beside it, told the game's moments by pccrowd_hook (src/game.h) at the cartridge routine that is
 * 95 PC's (the same engine: FallDown, checkgoal, wallcollb, puckglue, puckgoalie, AddPenalty2 ...). With "Crowd reactions" on
 * 95 PC's the PC's level drives the bed and the PC's reactions play (the cartridge's cheer, boo and groan are kept from the
 * chips); with the cartridge's, the bed follows the cartridge's own Crowdlevel through the same Crowd_Noise. Presentation only:
 * no game state is read back. The PC's random draws (randomd0) are the host's own (pccrowd_rand: from the game's frame and
 * clock), so the game's are never used. A rollback's frames played again are not counted twice (the frame number is the
 * game's: native_frames). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include "game.h"
#include "native.h"
#include "rules.h"
#include "../mods/pccoord.h"                  /* (cart_pc_speed: a cartridge speed in the PC's units) */
#include "pcsfx.h"
#include "pcsong.h"
#include "pccrowd.h"
#include "announcer.h"


static struct {
    SDL_mutex *lock;
    SDL_atomic_t react;                                  /* the row: 1 NHL 95 PC's reactions */
    int level;                                           /* 95 PC's Crowdlevel */
    int smooth, vol8, vol7;                              /* crowdsmooth, crowdvol8, crowdvol7 */
    int cheer, cheered;                                  /* the anthem's cheer is on (the bed plays it with the row off); it was raised */
    uint32_t seed;
    long last;                                           /* the last frame counted (native_frames) */
    int replaying;                                       /* a rollback's frames played again: not counted */
    long live;                                           /* (sound frames) the game's crowd still on */
    int fade, saved;                                     /* CrowdFadeOut running; the level it puts back */
    long fadeacc;
    int sounding;                                        /* the bed's voices are being sent */
} C = { .last = -1 };

static int pc(void) { return SDL_AtomicGet(&C.react) && pcsfx_found(); }
int pccrowd_reactions(void) { return pc(); }
int pccrowd_level(void) { return C.level; }
int pccrowd_new_frame(void) { return !C.replaying && native_frames() >= C.last; }
void pccrowd_set_reactions(int on)
{
    SDL_AtomicSet(&C.react, on ? 1 : 0);
}

static unsigned rnd(unsigned n)                          /* (under the lock) */
{
    uint32_t x = C.seed ? C.seed : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    C.seed = x;
    return n ? x % n : 0;
}
unsigned pccrowd_rand(unsigned n)
{
    if (!C.lock) return 0;
    SDL_LockMutex(C.lock);
    C.seed ^= (uint32_t)native_frames() * 2654435761u ^ (uint32_t)(uint16_t)g.gameclock << 7;
    unsigned r = rnd(n);
    SDL_UnlockMutex(C.lock);
    return r;
}

static int logging(void) { static int l = -1; if (l < 0) l = getenv("PCCROWD_LOG") != NULL; return l; }

/* CrowdNoiseOff (59748): both voices off */
static void noise_off(void)
{
    if (C.vol8 > 0) { pcsfx_crowd_midi(0, 0, 0x40, 0); C.vol8 = 0; }
    if (C.vol7 > 0) { pcsfx_crowd_midi(1, 0, 0x40, 0); C.vol7 = 0; }
}

/* Crowd_Noise (594CD) for the frames n of a pass, on the Sound Blaster (sounddev 2: none of the MT-32's +20h / +32h) */
static void crowd_noise(int n, int level)
{
    int step = n * 30;
    int d = level - C.smooth;
    if ((d < 0 ? -d : d) > step) C.smooth += d < 0 ? -step : step;
    else C.smooth = level;
    int s = C.smooth;
    int v = s < 0x200 ? 0 : s < 0x390 ? (s - 0x200) / 10 : ((s - 0x390) >> 2) + 0x28;
    if (v > 0x7F) v = 0x7F;
    int st = s / 12 + 0x0A;
    if (st > 0x7F) st = 0x7F;
    if (st < 0x0A) st = 0x0A;
    int on8 = 0, bend8 = 0x40;
    if (C.vol8 > 0 && v == 0) pcsfx_crowd_midi(0, 0, 0x40, 0);   /* (MidiSetVolume 0, MidiNoteOff) */
    else if (C.vol8 == 0 && v > 0) on8 = 1;                       /* (MidiProgramChange 7Dh, MidiNoteOn 24h, MidiPitchBend 40h) */
    if (v > 0) {
        if (v >= 0x7F || C.vol8 >= 0x7F) bend8 = 0x40 - (v >= 0x7F ? (int)rnd(6) : 0);
        pcsfx_crowd_midi(0, v, bend8, on8);
    }
    C.vol8 = v;
    int on7 = C.vol7 == 0 && st > 0;                              /* (MidiProgramChange 7Eh, MidiNoteOn 24h) */
    int pan = st / 3 + 0x20;
    if (st == 0x0A) pan += (int)rnd(6);
    pcsfx_crowd_midi(1, st, pan, on7);
    C.vol7 = st;
}

/* DecayCrowdLevel (615A2), its crowd part */
static void decay(void)
{
    if (C.level > 0x2BC) C.level -= 2;
    else if (C.level > 0x15E) C.level -= 3;
    C.level--;
    if (C.level < 0) {
        C.level = 0;
        if (rnd(0x10) == 0) C.level = (int)rnd(0x20);
    }
}

/* sfx (59884) of the crowd's programs: nothing while the announcer speaks (PaSpeechBusy); 7Dh raises the level 500 */
static void sfx_pc(int id)
{
    if (announcer_speaking()) return;
    if (logging()) fprintf(stderr, "pccrowd: frame %ld sfx %Xh\n", native_frames(), id);
    if (id == 0x7D) { C.level += 500; return; }
    if (id == 0x96) return;                              /* (an FM effect: 95 PC's FM effects are not played here) */
    pcsfx_play_prog(id);
}

static void up(int add, int cap) { if (C.level <= cap) { C.level += add; if (C.level > cap) C.level = cap; } }

/* the bed's level: the PC's, or with the cartridge's reactions the cartridge's (and the PC anthems' cheer) */
static int bed_level(void)
{
    if (pc()) return C.level;
    int l = (int16_t)g.Crowdlevel;
    if (l < 0) l = 0;
    return C.cheer && C.level > l ? C.level : l;
}

static void reset(void)
{
    C.level = 0;
    noise_off();
    C.smooth = C.vol8 = C.vol7 = 0;                      /* (CrowdNoiseReset) */
    C.cheer = 0;
}

static void tick(int n)
{
    long f = native_frames();
    if (C.last >= 0 && f <= C.last && f > C.last - 120) { C.replaying = 1; C.live = 30 * 800; return; }   /* (a rollback's frame again) */
    if (C.last < 0 || f < C.last - 120) reset();          /* (a state from far back, or the first frame) */
    C.replaying = 0;
    C.last = f;
    C.seed ^= (uint32_t)f * 2654435761u ^ (uint32_t)(uint16_t)g.gameclock << 11 ^ (uint32_t)(uint16_t)g.Crowdlevel;
    if (C.fade) { C.fade = 0; C.level = C.saved; }
    if (n < 1) n = 1;
    for (int i = 0; i < n; i++) decay();                 /* (periodicevents each game frame) */
    /* the anthem's end: assintroline's Crowdlevel 320h when the players leave their lines (the song's last note here,
     * pcsong_cheer_frame); with the PC anthems it plays whether or not the bed's row is on, as before */
    int at = hold_anthem_time(), cf = pcsong_cheer_frame();
    if (at >= 0 && cf >= 0 && at < cf) C.cheered = 0;
    else if (at >= cf && cf >= 0 && !C.cheered) {
        C.cheered = 1; C.cheer = 1; C.level = 0x320;
        if (logging()) fprintf(stderr, "pccrowd: the anthem's cheer at frame %d of the song\n", at);
    }
    if (C.cheer && C.level <= 0 && !pc()) C.cheer = 0;
    if (C.cheer && pc() && C.level <= 0) C.cheer = 0;
    int on = pcsfx_crowd_on() || C.cheer;
    if (on) crowd_noise(n, bed_level());
    else noise_off();
    C.sounding = on;
    C.live = 30 * 800;                                    /* (half a second of sound at 48 kHz: the cartridge's screens between plays do not stop the PC crowd) */
    if (logging()) fprintf(stderr, "pccrowd: frame %ld n %d clock %d level %d smooth %d v8 %d v7 %d%s\n", f, n, (int16_t)g.gameclock, bed_level(), C.smooth, C.vol8, C.vol7, pc() ? "" : " (cartridge's)");
}

/* UpdateTextOverlay's fan-o-meter (66E06): while overlay 0 is in its first steps and Crowdlevel under 5DCh, at step 1 at
 * least 280h, and 8 more a frame in steps 1-4, 8-12 and 17 on. With the cartridge's reactions it starts from the bed's level
 * and the bed plays it as the anthem's cheer (also with the bed's row off): the board's sound wherever the board is up. */
int pccrowd_fanometer(int stepidx)
{
    if (!C.lock) return 0;
    SDL_LockMutex(C.lock);
    if (pccrowd_new_frame()) {
        if (!pc() && !C.cheer) { int l = bed_level(); if (C.level < l) C.level = l; }
        if (C.level < 0x5DC) {
            if (stepidx == 1 && C.level < 0x280) C.level = 0x280;
            if ((stepidx >= 1 && stepidx < 5) || (stepidx > 7 && stepidx < 0xD) || stepidx > 0x10) C.level += 8;
        }
        if (!pc()) C.cheer = 1;
    }
    int l = C.level;
    SDL_UnlockMutex(C.lock);
    return l;
}

/* updatecrowdf (5C248), its crowd part, once a second */
static void second(void)
{
    if (!pc() || !(g.gmode & (1 << gmclock)) || C.level <= 0x258) return;
    int t = (1000 - C.level) / 4, n = t < 25 ? 25 : t;
    int r = (int)rnd((unsigned)n);
    if (r == 0) sfx_pc(0xA6);
    else if (r == 1) sfx_pc(0x96);
}

static void event(int ev, int arg)
{
    int before = C.level;
    switch (ev) {
    case PCC_PERIOD:
        if (g.gsp == 0) reset();                         /* (a new game: SetupGame's Crowdlevel 0 and CrowdNoiseReset) */
        else C.level = 0;                                /* (StartPer: gsp not 0) */
        break;
    case PCC_FALL: up(0x1F4, 0x3E8); break;              /* (FallDown: every fall) */
    case PCC_BOARDFALL: C.level += 0x64; break;          /* (FallDown: pinned to the boards) */
    case PCC_CARRIERFALL: sfx_pc(arg ? 0x7D : 0xA0); break;   /* (FallDown: the puck carrier's, away cheered and home booed) */
    case PCC_INJURY: up(300, 1000); sfx_pc(0xA1); break; /* (setInjuryType) */
    case PCC_POST: up(500, 1200); break;                 /* (checkgoal: off the post, the clock running) */
    case PCC_GLASS: up(1200, 1500); break;               /* (wallcollb: the glass) */
    case PCC_FACEOFF: up(200, 1000); break;              /* (puckglue: a face off won) */
    case PCC_GOALIEHIT:                                  /* (puckgoalie 57096: |puckvy| above FA0h, the clock running; arg bit 0 the away goalie, the rest |Yvel|) */
        if (!(g.gmode & (1 << gmclock)) && cart_pc_speed(arg >> 1, g.PalMode) > 0xFA0) sfx_pc(arg & 1 ? 0xA1 : 0x7D);
        break;
    case PCC_SHOT: up(100, 1000); break;                 /* (ChkShotStat) */
    case PCC_SAVE: up(0x96, 0x4B0); break;               /* (assgoalie's CROWDUP: a dive or a save) */
    case PCC_PENALTY: up(400, 800); sfx_pc(arg ? 0x7D : 0xA0); break;   /* (AddPenalty2: 7 and up, the cartridge's Eh and up) */
    case PCC_PENSHOT: C.level += 0x64; break;            /* (SetupPenaltyShot) */
    case PCC_PENPOST: if (C.level > 0x190) C.level = 0x190; break;   /* (PostPenaltyEvent) */
    case PCC_GOAL:                                       /* (Goal) */
        if (arg == 0) { C.level += 0x320; if (C.level > 0x7D0) C.level = 0x7D0; if (C.level < 0x708) C.level = 0x708; }
        else if (C.level < 0x320) C.level = 0x320;
        break;
    case PCC_GAMEEND:                                    /* (the game's end, findpc.c) */
        if ((int16_t)team_struct(0)->tmscore > (int16_t)team_struct(1)->tmscore) { up(0x3E8, 0x5DC); if (arg) C.level += 0x320; }   /* (arg: the game won the cup, IsCupClinched) */
        else if (C.level < 0x320) C.level = 0x320;
        break;
    case PCC_REFFALL: up(0x1F4, 0x3E8); sfx_pc(0x7D); break;   /* (FallDown for SortCords 10h) */
    default: break;
    }
    if (logging() && ev > PCC_SECOND) fprintf(stderr, "pccrowd: frame %ld event %d (%d) level %d -> %d (gsp %d clock %d)\n", native_frames(), ev, arg, before, C.level, (int16_t)g.gsp, (int16_t)g.gameclock);
}

static void hook(int ev, int arg)
{
    if (!g.demoflag || !C.lock) return;
    SDL_LockMutex(C.lock);
    int fresh;
    if (ev == PCC_TICK) { tick(arg); fresh = !C.replaying; pcsfx_tick(); }
    else {
        fresh = !C.replaying && native_frames() >= C.last;
        if (!fresh || ev == PCC_SONG) ;
        else if (ev == PCC_SECOND) second();
        else if (ev == PCC_FIGHTCROWD) pcsfx_react_mute(0);   /* (no fights in 95 PC: the cartridge's cheer or boo) */
        else if (pc()) {
            if (ev == PCC_CARRIERFALL || ev == PCC_INJURY || ev == PCC_GOALIEHIT || ev == PCC_PENALTY || ev == PCC_FACEOFF) pcsfx_react_mute(1);
            event(ev, arg);
        } else if (ev == PCC_PERIOD && g.gsp == 0) reset();
    }
    SDL_UnlockMutex(C.lock);
    if (ev == PCC_SONG) { pcsong_song_moment(arg, fresh); return; }   /* (each time, a rollback's frames too: which source sounds it) */
    if (fresh && ev != PCC_TICK) pcsong_crowd_event(ev, arg);   /* (the rink organ's cues: native/pcsong.c) */
}

/* the sound's thread: the game's crowd stopped (the pause, the menus): CrowdFadeOut, 50 a tick of 100 Hz with Crowd_Noise(2),
 * then CrowdNoiseOff and the level put back */
void pccrowd_audio(int frames, unsigned rate)
{
    if (!C.lock || !rate) return;
    SDL_LockMutex(C.lock);
    if (C.live > 0) {
        C.live -= (long)frames * 48000 / rate;
        if (C.live <= 0 && C.sounding) { C.fade = 1; C.saved = C.level; C.fadeacc = 0; if (!pc()) C.level = bed_level(); }
    }
    if (C.fade == 1) {
        C.fadeacc += frames;
        while (C.fadeacc >= (long)rate / 100) {
            C.fadeacc -= (long)rate / 100;
            if (C.level > 0) {
                C.level -= 50;
                if (C.level < 0) C.level = 0;
                crowd_noise(2, C.level);
            } else {
                noise_off();
                C.level = C.saved;
                C.fade = 2;                              /* (done: until the game's crowd is back) */
                C.sounding = 0;
                break;
            }
        }
    }
    SDL_UnlockMutex(C.lock);
}

void pccrowd_start(void)
{
    if (C.lock) return;
    C.lock = SDL_CreateMutex();
    pccrowd_hook = hook;
}
