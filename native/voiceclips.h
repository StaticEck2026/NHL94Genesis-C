/* The new voice clips (mods/voice-clips: original voices for the teams and players the retail voices never had), the
 * Game page's "New voice clips" row. Sound and the Sega CD scouting report's text only: nothing here is game state, a rule,
 * a saved state or part of online play. Off (the default), and in make VANILLA=1 (native/vanilla/stubs.c), nothing
 * changes. Each role follows the row that already plays its retail voice: the rink announcer's and the highlight line's
 * clips the "Rink announcer" row (native/announcer.c), the scouting host's the "Ron Barr scouting voice" row
 * (native/segacd.c). A new clip only adds to a retail sentence: without the retail voice's own files, nothing is said. */
#pragma once
#include <stdint.h>

enum { VC_RINK, VC_HIGHLIGHTS, VC_SCOUT, VC_ROLES };       /* clips.csv's roles: rink-announcer, highlights-host, scouting-host */

void voiceclips_start(void);                /* look for the folder (a thread): beside the program, in mods/voice-clips, $NHL94_VOICE_CLIPS */
int voiceclips_load_dir(const char *dir);   /* (headless --voice-clips DIR) that folder, now; 1 when any clip was found */
void voiceclips_wait(void);
int voiceclips_searched(void);
int voiceclips_found(void);                 /* the search ended with clips found */
void voiceclips_set(int on);                /* the row */
int voiceclips_on(void);                    /* the row is on and clips were found */
void voiceclips_set_log(int on);
void voiceclips_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* VOICE_LOG / --voice-log: one line a clip */

/* the clips.csv set team t of the active roster set belongs to ("2025-26 Opening Night" ... "2026 Olympics"), NULL for the
 * cartridge's and the Sega CD's teams and for a roster set the clips were not made for; abbr (8 bytes): its abbreviation */
const char *voiceclips_team_set(uint16_t team, char abbr[8]);

/* a rink announcer or highlights host clip by its clips.csv name ("SEA.TEA", "OLY.RNK", "FIGHTING.PEN") for a team of set
 * (NULL: only the clips of "all sets"): its samples at 11025 Hz, mono, read when the folder was; NULL none */
const int16_t *voiceclips_short(int role, const char *clip, const char *set, long *len, const char **file);

/* ---- the scouting report (native/segacd.c) ----
 * scout_begin: the MATCHUPS screen opened with the disc's report (cd_scout_hook CD_SCOUT_ON): the paragraphs that take new
 * clips (the home team's welcome, the teams' write-ups, the matchups' players) are worked out from the game's teams and read
 * on a thread. scout_paragraph: paragraph n of the disc's numbering starts (CD_EV_PARAGRAPH): its new clip when one is ready
 * (its index), VC_SILENT for a modern set's with none, else -1 (the disc's own). The rest by that index. */
enum { VC_SILENT = -2, VC_SILENT_FRAMES = 120 };            /* scout_paragraph: a modern set's paragraph with no clip: no voice, no words,
                                                             * its matchup on screen two seconds */
void voiceclips_scout_begin(int disc);                     /* disc 0: not the disc's report (nothing new is said) */
int voiceclips_scout_paragraph(int n);
int16_t *voiceclips_scout_copy(int idx, long *len);        /* a copy of its samples (16276 Hz mono, SDL_free it); NULL not ready */
int voiceclips_verify(const char *csv);                     /* (--voice-verify FILE) every file of a pcm_sha256.csv decoded and compared: 0 all equal */
void voiceclips_coverage(void);                            /* (VOICE_COVERAGE=1) which matchup players have their own clip */
int voiceclips_scout_frames(int idx);                      /* its length in game frames (60 a second) */
const uint8_t *voiceclips_scout_text(int idx);             /* its words for the text player: ASCII, "\r\n" at the end */
