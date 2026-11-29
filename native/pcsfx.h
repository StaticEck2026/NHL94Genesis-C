/* NHL 95 PC's goal siren, end of period horn and sound effects beside the cartridge game (native/pcsfx.c). */
#pragma once
#include <stdint.h>

void pcsfx_start(void);                      /* look for PCFF001.DIG beside the program (a thread) and hook the game's siren and horn */
void pcsfx_wait(void);                       /* (headless) until the search ends */
int pcsfx_searched(void);
int pcsfx_found(void);                       /* 1 when the samples were read (after the search) */
void pcsfx_set_goal(int on);                 /* the Game page: the goal siren, 0 the cartridge's, 1 NHL 95 PC's */
void pcsfx_set_horn(int on);                 /* the same for the end of the period */
int pcsfx_mutes(uint32_t stream);            /* (the game's thread) 1: a track slot at this stream is a cartridge sound this plays in place of */
void pcsfx_mix(int16_t *out, int frames, unsigned rate);   /* the sounds into a frame of sound */
void pcsfx_stop(void);
int pcsfx_load_file(const char *path);       /* testing: a PCFF001.DIG read in place of the search (--pc-sfx FILE) */
void pcsfx_set_crowd(int on);                /* the Game page: NHL 95 PC's crowd bed on top of the game's crowd meter */
void pcsfx_set_crowd_vol(int pct);           /* its volume, percent */
int pcsfx_crowd_on(void);                    /* the Game page's PC crowd bed row */
void pcsfx_react_mute(int on);               /* 1: the cartridge's cheer, boo and groan kept from the chips (95 PC's crowd reactions) */
void pcsfx_crowd_midi(int voice, int vol, int bend, int note);   /* the crowd bed's voice 8 (0) or 7 (1): MIDI volume, pitch bend, a note on */
int pcsfx_play_prog(int prog);               /* the crowd's programs A0h, A1h, A6h from their start; 0 none */
void pcsfx_set_sfx(int on);                  /* the Game page: 0 the cartridge's sound effects, 1 NHL 95 PC's (its PCFF001.PAT programs) */
int pcsfx_sfx_found(void);                   /* 1 when the disc image's PCFF001.PAT and .TIM were read (after the search) */
int pcsfx_takes(int id);                     /* (the game's thread) 1: the cartridge's effect id is one NHL 95 PC's plays in place of */
void pcsfx_tick(void);                       /* (the game's thread, each game frame) */
