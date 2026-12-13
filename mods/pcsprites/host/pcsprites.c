/* RULE_PCSPRITES's host side (mods/pcsprites/pcsprites.c draws): where its data is, and the bus window it serves to the VDP's DMA.
 *
 * The data is the NHL 94 Genesis ROM build's output/pcs folder (its mods/pcsprites, made by the jersey-templates scripts from
 * NHL 95 PC's pictures and the cartridge's sprites: never in this repository). It is looked for, in order:
 *   NHL94_PCS              a folder named in the environment;
 *   <roster set>/pcs       the roster set's own (a league's data is made for its teams: PcsNumTeams must be its team count);
 *   pcs beside the program (for the cartridge's rosters, or any set without its own). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native.h"
#include "rom.h"
#include "rules.h"

static const char *pcs_dir(int k)
{
    static char buf[3][700];
    if (k == 0) {
        const char *env = getenv("NHL94_PCS");
        snprintf(buf[0], sizeof buf[0], "%s", env && *env ? env : "");
        return buf[0];
    }
    if (k == 1) {
        const char *d = rosters_dir();
        if (!d || !*d) buf[1][0] = 0;
        else snprintf(buf[1], sizeof buf[1], "%s/pcs", d);
        return buf[1];
    }
    if (k == 2) {
        char *base = SDL_GetBasePath();
        snprintf(buf[2], sizeof buf[2], "%spcs", base ? base : "");
        if (base) SDL_free(base);
        return buf[2];
    }
    return NULL;
}

/* the first folder is the one a change of roster set changes (the cache's key): the environment's, then the set's */
static const char *pcs_dir_keyed(int k)
{
    static char key[1400];
    if (k == 0) {
        snprintf(key, sizeof key, "%s|%s", pcs_dir(0), pcs_dir(1));
        return key;
    }
    return pcs_dir(k - 1);
}

void pcsprites_start(void)
{
    pcs_dir_hook = pcs_dir_keyed;
    rom_far_hook2 = pcs_far;
}
