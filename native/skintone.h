/* Skin tones (the Game page's Skin tones row): each skater's and goalie's face in his own skin tone, from the roster set's skin.csv
 * (team,number,name,tone) or, for the 1993-94 rosters, this file's own short list. The cartridge draws every face in colours 6 and 7
 * of the team's palette, one pair for the whole team; this recolours those pixels of each man in the finished picture only (as the
 * host's other layers do): nothing in the game changes, so frame hashes, saved states, replays and online play are the same on or
 * off. The big face-off close-up's two players too (their faces are colours 6 and 7 of their team's line, the cartridge's or
 * RULE_FACEOFF_PC's). The tones: 0 the cartridge's own, 1 medium, 2 brown, 3 dark brown, 4 light tan. */
#pragma once
#include <stdint.h>

struct mdrt_vdp;

void skintone_set(int on);
int skintone_on(void);
/* (tests, --skin-tones-test N) every man in tone N (1-4), so a check sees the option's pixels whoever is on the ice */
void skintone_test(int tone);

/* the roster set in use has changed: each player's tone read again (rosters.c) */
void skintone_rosters(void);

/* object sc's (0-11: the skaters and goalies) tone now, 0 the cartridge's own skin */
int skintone_of(int sc);

/* 1: the port's layers.c and the 16:9 sides call skintone_present / skintone_sides themselves; 0: an extension that replaces this
 * file (its EXT_OUT) draws them in its own layers */
int skintone_port_draws(void);
/* the cartridge's men in the picture (layers.c, after an extension's layers under white ice, through the fades) */
void skintone_present(const struct mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch);
/* and past the 16:9 picture's edges (after ext_sides: wide.c, stands.c; vm as wide_line's) */
void skintone_sides(const struct mdrt_vdp *vdp, uint32_t *out, int opitch, int M, int vm, int w, int h);
