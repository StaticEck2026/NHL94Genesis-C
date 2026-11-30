/* NHL 95 PC's crowd beside the cartridge game (native/pccrowd.c): its crowd level, its bed's two voices and its reactions. */
#pragma once

void pccrowd_start(void);                    /* hook the game's crowd moments (src/game.h pccrowd_hook) */
void pccrowd_set_reactions(int pc);          /* the Game page's "Crowd reactions": 0 the cartridge's, 1 NHL 95 PC's */
int pccrowd_reactions(void);                 /* 1 when 95 PC's reactions are in effect (the row on and the PC files found) */
void pccrowd_audio(int frames, unsigned rate);   /* (the sound's thread, from pcsfx_mix) the fade when the rink is left */
unsigned pccrowd_rand(unsigned n);           /* 0 .. n-1, from the game's state (a host draw: the game's own is never touched) */
int pccrowd_level(void);                     /* (tests) the PC crowd level */
int pccrowd_new_frame(void);                 /* 0 while a rollback plays frames again (their sounds were played) */
int pccrowd_fanometer(int stepidx);          /* (the game's thread) the LED board's fan-o-meter at step stepidx: its Crowdlevel swell; the level */
