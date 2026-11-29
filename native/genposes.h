#ifndef GENPOSES_H
#define GENPOSES_H
#include <stdint.h>

/* a picture in the cartridge's colours: px 0 clear, else palette line * 16 + colour (a team's on line 2); (xo, yo) its origin */
typedef struct { int w, h, xo, yo; uint8_t *px; } genpic;

int genposes_load(const char *base);         /* read Abdul's backport folder (pc_to_genesis_backport) beside the program: 1 found */
int genposes_have(void);
const char *genposes_dir(void);              /* the backport folder read (its ../ppv_banks: the Genesis-only frames in PC colours), or NULL */
const genpic *genposes_pc(int pc);           /* NHL 95 PC frame pc (from 0) redrawn in the cartridge's style, or NULL */
int genposes_native(int pc, int *flip);      /* the cartridge's frame that already draws PC frame pc (0 none), mirrored or not */
const genpic *genposes_cart(int fr);         /* the cartridge's own frame fr, decoded (the game thread) */
#endif
