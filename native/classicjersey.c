/* Abdul's own edits to the classic roster sets' jerseys (classicjersey.h). rosters/jerseyfixes-classic.txt, one jersey a line:
 *
 *     season team jersey what=value ...
 *
 * season 1992-93-cart (the cartridge's teams), 1992-93-segacd (the Sega CD's) or 1993-94 (the built-in 1993-94 sets, both);
 * team the cartridge's abbreviation (ANH BOS ... LA NJ OTW ... WPG); jersey home or away; then
 *   gen.N=XXXX    the Genesis palette's colour N (0 ... 15) that word, or gen.N=RRGGBB the nearest
 *   px.XX=RRGGBB  NHL 95 PC's colour number XX (90 ... FF, hex) exactly that; px.XX=- the body's (A5)
 * Lines of a jersey add up; # starts a comment. The same keys as mods/rosters-modern/jerseyfixes.txt's gen. and px. (Studio's
 * export). The Genesis colours go into the teams' tables (roster_team) when the set is put in use and the option is on, and come
 * back out when it is turned off; the PC's are made each frame (pcspr.c's jersey_colours_pc). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "game.h"
#include "rosters.h"
#include "classicjersey.h"

#define TEAMS 64
#define PCN 112                                   /* (0x90 ... 0xFF) */
static struct edit {
    uint8_t gen_set[2][16]; uint16_t gen[2][16];   /* (home, away) */
    uint8_t px_set[2][PCN]; uint8_t px[2][PCN][3]; /* (px_set 1 that colour, 2 the body's) */
    uint8_t any[2];
} ed[TEAMS];
static uint16_t orig[TEAMS][2][16];               /* (the teams' own Genesis colours, the set's) */
static int nteams, on;

static int hexval(const char *s, int n, unsigned *v)
{
    *v = 0;
    for (int i = 0; i < n; i++) {
        int c = s[i], d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        *v = *v << 4 | (unsigned)d;
    }
    return s[n] && s[n] != ' ' && s[n] != '\t' && s[n] != '\r' && s[n] != '\n' ? -1 : 0;
}

static void apply_gen(void)
{
    for (int t = 0; t < nteams; t++)
        for (int j = 0; j < 2; j++)
            for (int k = 0; k < 16; k++)
                roster_team[t].colours[j][k] = on && ed[t].gen_set[j][k] ? ed[t].gen[j][k] : orig[t][j][k];
}

void classicjersey_set(int v) { on = v != 0; apply_gen(); }

void classicjersey_load(const char *season, const char *path, const char *const *abbr, int teams)
{
    memset(ed, 0, sizeof ed);
    nteams = teams < TEAMS ? teams : TEAMS;
    for (int t = 0; t < nteams; t++) memcpy(orig[t], roster_team[t].colours, sizeof orig[t]);
    FILE *f = season && path ? fopen(path, "r") : NULL;
    if (!f) { nteams = 0; return; }
    char line[4096];
    int n = 0;
    while (fgets(line, sizeof line, f)) {
        n++;
        char *save = NULL, *se = SDL_strtokr(line, " \t\r\n", &save), *tm = SDL_strtokr(NULL, " \t\r\n", &save), *jn = SDL_strtokr(NULL, " \t\r\n", &save);
        if (!se || se[0] == '#' || !tm || !jn || SDL_strcasecmp(se, season)) continue;
        int j = !SDL_strcasecmp(jn, "home") ? 0 : !SDL_strcasecmp(jn, "away") ? 1 : -1, t;
        for (t = 0; t < nteams && (!abbr[t] || SDL_strcasecmp(abbr[t], tm)); t++) {}
        if (j < 0 || t >= nteams) { fprintf(stderr, "%s:%d: no %s %s in this set\n", path, n, tm, jn); continue; }
        for (char *w; (w = SDL_strtokr(NULL, " \t\r\n", &save)); ) {
            char *eq = strchr(w, '=');
            unsigned k, v;
            if (!eq) continue;
            *eq++ = 0;
            if (!SDL_strncasecmp(w, "gen.", 4) && (k = (unsigned)atoi(w + 4)) < 16) {
                size_t l = strlen(eq);
                if (l == 4 && !hexval(eq, 4, &v)) ed[t].gen[j][k] = (uint16_t)(v & 0x0EEE);
                else if (l == 6 && !hexval(eq, 6, &v)) ed[t].gen[j][k] = (uint16_t)((v >> 21 & 7) << 1 | (v >> 13 & 7) << 5 | (v >> 5 & 7) << 9);
                else { fprintf(stderr, "%s:%d: %s=%s: not a colour\n", path, n, w, eq); continue; }
                ed[t].gen_set[j][k] = 1;
            } else if (!SDL_strncasecmp(w, "px.", 3) && strlen(w) == 5 && !hexval(w + 3, 2, &k) && k >= 0x90 && k <= 0xFF) {
                if (!strcmp(eq, "-")) ed[t].px_set[j][k - 0x90] = 2;
                else if (strlen(eq) == 6 && !hexval(eq, 6, &v)) {
                    ed[t].px_set[j][k - 0x90] = 1;
                    ed[t].px[j][k - 0x90][0] = (uint8_t)(v >> 16); ed[t].px[j][k - 0x90][1] = (uint8_t)(v >> 8); ed[t].px[j][k - 0x90][2] = (uint8_t)v;
                } else { fprintf(stderr, "%s:%d: %s=%s: not a colour\n", path, n, w, eq); continue; }
                ed[t].any[j] = 1;
            } else fprintf(stderr, "%s:%d: %s: not an edit (gen.N, px.XX)\n", path, n, w);
        }
    }
    fclose(f);
    apply_gen();
}

int classicjersey_pc_has(int tm, int which) { return on && tm >= 0 && tm < nteams && which >= 0 && which < 2 && ed[tm].any[which]; }

int classicjersey_pc(int tm, int which, uint8_t rgb[112][3])
{
    if (!classicjersey_pc_has(tm, which)) return 0;
    const struct edit *e = &ed[tm];
    for (int i = 0; i < PCN; i++) if (e->px_set[which][i] == 1) memcpy(rgb[i], e->px[which][i], 3);
    for (int i = 0; i < PCN; i++) if (e->px_set[which][i] == 2) memcpy(rgb[i], rgb[0xA5 - 0x90], 3);
    return 1;
}
