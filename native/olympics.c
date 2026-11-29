/* New Olympic Tournament (Abdul 2026-11-28: "Olympics teams shouldn't be in playoffs, but you should be able to
 * do New Olympic Tournament"): the Game page's "Olympic tournament" row picks a country (Off: the cartridge's
 * playoffs). With a roster set that has the 2026 Olympic men's teams (past its playoff teams, by abbreviation),
 * the setup menu's Play Mode gains New Tournament (after Shootout; New Playoffs stays the NHL's, Abdul 2026-11-29), which
 * plays their knockout, Team 1 one of the countries: a qualification round (seeds 5-12: 5 v 12, 6 v 11, 7 v 10, 8 v 9),
 * the quarterfinals (the top four against them), the semifinals and the gold medal game. Seeds by the teams'
 * ratings (TeamRatings).
 *
 * The game's playoffs are a tree of 16 (playoffseats: a row the round's pairs, each later round the winners). The
 * tournament is one row of its own, the last draw's (put back from the roster set when the row is off): the top
 * four seeds paired with themselves in the first round (a bye: either way the seed goes on), the eight others in
 * the qualification pairs. A top-four country starts at the quarterfinals (gamelevel 1, the qualification games
 * decided at random, as the game decides the other series); the others play the qualification game. The game's
 * code only calls new_playoffs_hook after NewPO (src/setup.c), NULL unless the window sets it. */
#include <string.h>
#include "game.h"
#include "rosters.h"
#include "native.h"

static const char *const nation[OLYMPICS_NATIONS] = { "CAN", "USA", "SWE", "FIN", "CZE", "SUI", "GER", "SVK", "LAT", "DEN", "ITA", "FRA" };
static int chosen;                                        /* the Game page's row: 0 off, else on (1: Canada first; Team 1 picks on the setup menu) */
static uint8_t keep_row[16];                              /* (the roster set's last draw, while the tournament has it) */
static int kept = -1;                                     /* (its row: -1 none kept) */
static int picked = -1;                                   /* (Team 1's country on the setup menu: NewPO's tree has put an NHL team in Team 1 by the time the hook runs) */

static int abbr_is(uint16_t t, const char *a)
{
    const struct RosterText *x = &rosters_team(t)->abbr;
    unsigned len = (unsigned)(x->s[0] << 8 | x->s[1]);
    size_t n = strlen(a);
    return len >= 2 && len - 2 >= n && !memcmp(x->s + 2, a, n) && (len - 2 == n || x->s[2 + n] == 0);
}

/* the roster set's team of nation k (not a playoff team), or -1 */
static int team_of(int k)
{
    for (uint16_t t = rosters.playoff_teams; t < rosters.teams && t < ROSTERS_MAX; t++)
        if (abbr_is(t, nation[k])) return t;
    return -1;
}

/* the 12 seeded, best first (ties by the list's order): 0 when the roster set does not have them all */
static int seeds(int s[OLYMPICS_NATIONS])
{
    for (int k = 0; k < OLYMPICS_NATIONS; k++) if ((s[k] = team_of(k)) < 0) return 0;
    for (int i = 1; i < OLYMPICS_NATIONS; i++)           /* (insertion: stable) */
        for (int j = i; j > 0 && rosters_team((uint16_t)s[j])->rating > rosters_team((uint16_t)s[j - 1])->rating; j--) {
            int x = s[j]; s[j] = s[j - 1]; s[j - 1] = x;
        }
    return 1;
}

/* the tournament's row: pairs (S1 bye, S8 v S9), (S4 bye, S5 v S12), (S2 bye, S7 v S10), (S3 bye, S6 v S11) */
static void tree_row(const int s[OLYMPICS_NATIONS], uint8_t row[16])
{
    static const int8_t at[16] = { 0, 0, 7, 8, 3, 3, 4, 11, 1, 1, 6, 9, 2, 2, 5, 10 };
    for (int i = 0; i < 16; i++) row[i] = (uint8_t)s[at[i]];
}

static int row_index(void) { return rosters.playoff_rows ? rosters.playoff_rows - 1 : 0; }

void olympics_apply(void)
{
    int s[OLYMPICS_NATIONS];
    kept = -1;
    setup_extra_mode = 0;
    if (!chosen || !rosters.playoff_rows || !seeds(s)) return;
    setup_extra_mode = 1;                                 /* (New Tournament on the setup menu, after Shootout: New Playoffs stays the NHL's, Abdul 2026-11-29) */
    int r = row_index();
    memcpy(keep_row, roster_seats[r], 16);
    kept = r;
    tree_row(s, roster_seats[r]);
}

static int is_nation(int t) { for (int k = 0; k < OLYMPICS_NATIONS; k++) if (team_of(k) == t && t >= 0) return 1; return 0; }

static void new_playoffs(void)
{
    if (g.OptPlayMode != 5) return;                       /* (New Playoffs: the NHL's, as the cartridge's) */
    int s[OLYMPICS_NATIONS], me = is_nation(picked) ? picked : chosen ? team_of(chosen - 1) : -1;
    if (me < 0 || kept < 0 || !seeds(s)) return;
    g.postarts = (uint16_t)kept;
    int seed = 0;
    while (s[seed] != me) seed++;
    const uint8_t *row = roster_seats[kept];
    uint16_t slot = 0;
    while (row[slot] != me) slot++;
    g.potreeteam = slot;
    g.WinBits = 0;
    g.gamelevel = 0;
    if (seed < 4) {                                       /* a bye: the qualification decided as the game decides others */
        for (int pair = 1; pair < 8; pair += 2) if (randomd0(2)) g.WinBits |= (uint16_t)(1u << pair);
        g.gamelevel = 1;
    }
    MakeTree();
}

/* the setup menu's sixth play mode (src/optsetup.c setup_extra_*): its name, and Team 1 stepping through the countries */
static struct Text mode_text(void)
{
    static const uint8_t word[] = { 0, 16, 'N', 'e', 'w', ' ', 'T', 'o', 'u', 'r', 'n', 'a', 'm', 'e', 'n', 't', 0, 0 };   /* (a String: its length word, the letters, a 0) */
    return (struct Text){ word, 0 };
}
static uint16_t mode_team(uint16_t team, int16_t d2)
{
    int k = 0;
    while (k < OLYMPICS_NATIONS && team_of(k) != (int)team) k++;
    if (k == OLYMPICS_NATIONS) { k = chosen ? chosen - 1 : 0; d2 = 0; }   /* (not a country: the Game page's) */
    for (int n = 0; n < OLYMPICS_NATIONS; n++) {         /* (the next the roster set has) */
        k = ((k + d2) % OLYMPICS_NATIONS + OLYMPICS_NATIONS) % OLYMPICS_NATIONS;
        if (team_of(k) >= 0) return (uint16_t)(picked = team_of(k));
        if (d2 == 0) d2 = 1;
    }
    return team;
}

void olympics_set(int value)
{
    int v = value > 0 ? 1 : 0;                            /* (Off / On; an older settings file's country reads as On) */
    if (kept >= 0) memcpy(roster_seats[kept], keep_row, 16);   /* (the roster set's draw back) */
    kept = -1;
    picked = -1;
    chosen = v;
    new_playoffs_hook = new_playoffs;
    setup_extra_mode_text = mode_text;
    setup_extra_team = mode_team;
    olympics_apply();
}

const char *olympics_nation(int k) { return k >= 0 && k < OLYMPICS_NATIONS ? nation[k] : ""; }
