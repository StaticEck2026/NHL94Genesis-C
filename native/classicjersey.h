/* Abdul's own edits to the classic roster sets' jerseys (rosters/jerseyfixes-classic.txt, made by NHL9X Studio's jersey editor):
 * the cartridge's 1992-93 teams, the Sega CD's, and the built-in 1993-94 sets' (Opening Night and Trade Deadline share theirs).
 * An option: off, the jerseys are the cartridge's and NHL 95 PC's own. Not in the vanilla build (native/vanilla/stubs.c). */
#pragma once
#include <stdint.h>

/* the Game page's "Classic jersey edits" (frontend.c, --classic-jerseys): 1 on */
void classicjersey_set(int on);
/* rosters.c, after a roster set is put in use: its season key ("1992-93-cart", "1992-93-segacd", "1993-94"; NULL a set of its
 * own, which has none), the edits' file, and each of its teams' cartridge abbreviation (teams of them) */
void classicjersey_load(const char *season, const char *path, const char *const *abbr, int teams);
/* NHL 95 PC's sprites (pcspr.c): team tm's jersey which (0 home, 1 away) has edits; and those edits made to rgb (the colour
 * numbers 0x90 ... 0xFF, as the record has them), 1 if any */
int classicjersey_pc_has(int tm, int which);
int classicjersey_pc(int tm, int which, uint8_t rgb[112][3]);
