/* mods/season/leaguefmt.c: a league folder's format.ini and divisions.csv as SeasonFormat's bytes (make leaguefmttest) */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "leaguefmt.h"

static const char *teams[32];
static int nteams;
static int team_of(const char *ab) { for (int t = 0; t < nteams; t++) if (!strcmp(teams[t], ab)) return t; return -1; }
static char dir[256];
static void put(const char *name, const char *text)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "w");
    assert(f);
    fputs(text, f);
    fclose(f);
}
static void drop(const char *name) { char p[512]; snprintf(p, sizeof p, "%s/%s", dir, name); remove(p); }
static void divisions(const char *const *names, const char *const *confs, const int *sizes, int n)
{
    char buf[4096] = "team,division,conference\n";
    int t = 0;
    for (int d = 0; d < n; d++)
        for (int k = 0; k < sizes[d]; k++) { char row[80]; snprintf(row, sizeof row, "%s,%s,%s\n", teams[t++], names[d], confs[d]); strcat(buf, row); }
    put("divisions.csv", buf);
}

int main(void)
{
    static char ab[32][4];
    for (int t = 0; t < 32; t++) { snprintf(ab[t], sizeof ab[t], "T%02d", t); teams[t] = ab[t]; }
    snprintf(dir, sizeof dir, "/tmp/leaguefmt-test-%d", (int)getpid());
    char cmd[300];
    snprintf(cmd, sizeof cmd, "mkdir -p %s", dir);
    assert(!system(cmd));
    uint8_t b[SF_BYTES];
    char why[300];

    /* nothing: 0 */
    nteams = 26;
    assert(league_format(dir, 26, team_of, b, why, sizeof why) == 0);

    /* 1993-94: 26 teams, Northeast 7, Atlantic 7, Central 6, Pacific 6; top 8 a conference, winners first, re-seeded */
    put("format.ini", "[season]\ngames = 84\n[conferences]\nEastern = Northeast, Atlantic\nWestern = Central, Pacific\n"
                      "[playoffs]\nteams = 16\ndivision_spots = 1\nseeding = conference\ndivision_winners_first = yes\nbracket = reseed\nseries = 7,7,7,7\n");
    { const char *n[] = { "Northeast", "Atlantic", "Central", "Pacific" }, *c[] = { "Eastern", "Eastern", "Western", "Western" }; int s[] = { 7, 7, 6, 6 }; divisions(n, c, s, 4); }
    assert(league_format(dir, 26, team_of, b, why, sizeof why) == 1);
    assert(b[SF_TEAMS] == 26 && b[SF_LAST] == 25 && b[SF_DIVISIONS] == 4 && b[SF_CONFDIVS] == 2);
    assert(b[SF_SEEDING] == 0 && b[SF_SPOTS] == 1 && b[SF_WINNERS_FIRST] == 1 && b[SF_RESEED] == 1 && b[SF_GAMES] == 84 && b[SF_CONFERENCES] == 2);
    assert(b[SF_WINS] == 4 && b[SF_WINS + 3] == 4);
    assert(b[SF_GROUPS] == 7 && b[SF_GROUPS + 1] == 0 && b[SF_GROUPS + 9] == 7 && b[SF_GROUPS + 18] == 6 && b[SF_GROUPS + 27] == 6 && b[SF_GROUPS + 28] == 20);
    assert(!memcmp(b + SF_TITLES + 5, "EASTERN CONFERENCE  ", 20) && !memcmp(b + SF_TITLES + 28, "NORTHEAST DIV.", 14));
    assert(b[SF_TITLES] == 0 && b[SF_TITLES + 1] == 42 && b[SF_TITLES + 2] == 0xFF);

    /* best of 5 first round: 3 wins; the final must be 7 or 1 */
    put("format.ini", "[conferences]\nEastern = Northeast, Atlantic\nWestern = Central, Pacific\n[playoffs]\ndivision_spots = 4\nseeding = division\nseries = 5,7,7,7\n");
    assert(league_format(dir, 26, team_of, b, why, sizeof why) == 1 && b[SF_WINS] == 3 && b[SF_WINS + 1] == 4 && b[SF_SPOTS] == 4 && b[SF_RESEED] == 0);
    put("format.ini", "[playoffs]\nseries = 7,7,7,5\n");
    assert(league_format(dir, 26, team_of, b, why, sizeof why) == -1 && strstr(why, "final"));

    /* no format.ini: today's NHL playoffs, divisions.csv's conferences in its order */
    drop("format.ini");
    nteams = 32;
    { const char *n[] = { "Pacific", "Central", "Atlantic", "Metropolitan" }, *c[] = { "west", "west", "east", "east" }; int s[] = { 8, 8, 8, 8 }; divisions(n, c, s, 4); }
    assert(league_format(dir, 32, team_of, b, why, sizeof why) == 1);
    assert(b[SF_SEEDING] == 1 && b[SF_SPOTS] == 3 && b[SF_GAMES] == 82 && b[SF_DIVISIONS] == 4 && b[SF_GROUPS + 27] == 8);
    assert(!memcmp(b + SF_TITLES + 5, "WESTERN CONFERENCE", 18) && !memcmp(b + SF_TITLES + SF_TITLE_ROOM * 3 + 28, "METROPOLITAN  ", 14));

    /* rules: 9 in a division, a team in none, a division of 1 */
    { const char *n[] = { "A", "B", "C", "D" }, *c[] = { "E", "E", "W", "W" }; int s[] = { 9, 7, 8, 8 }; divisions(n, c, s, 4); }
    assert(league_format(dir, 32, team_of, b, why, sizeof why) == -1 && strstr(why, "more than 8"));
    { const char *n[] = { "A", "B", "C", "D" }, *c[] = { "E", "E", "W", "W" }; int s[] = { 8, 8, 8, 7 }; divisions(n, c, s, 4); }
    assert(league_format(dir, 32, team_of, b, why, sizeof why) == -1 && strstr(why, "no division"));
    /* six divisions (1998-2013), 30 teams, conference seeding */
    nteams = 30;
    put("format.ini", "[conferences]\nEastern = Northeast, Atlantic, Southeast\nWestern = Central, Northwest, Pacific\n[playoffs]\ndivision_spots = 1\nseeding = conference\nbracket = reseed\n");
    { const char *n[] = { "Northeast", "Atlantic", "Southeast", "Central", "Northwest", "Pacific" }, *c[] = { "Eastern", "Eastern", "Eastern", "Western", "Western", "Western" }; int s[] = { 5, 5, 5, 5, 5, 5 }; divisions(n, c, s, 6); }
    assert(league_format(dir, 30, team_of, b, why, sizeof why) == 1 && b[SF_DIVISIONS] == 6 && b[SF_CONFDIVS] == 3 && b[SF_GROUPS + 9 * 5] == 5);
    assert(b[SF_OVERTIME] == 0);
    /* overtime: a shootout league (2), ties + overtime losses (1), a tie (0, the cartridge's), nothing else */
    put("format.ini", "[season]\novertime = shootout\n[conferences]\nEastern = Northeast, Atlantic, Southeast\nWestern = Central, Northwest, Pacific\n[playoffs]\ndivision_spots = 1\nseeding = conference\n");
    assert(league_format(dir, 30, team_of, b, why, sizeof why) == 1 && b[SF_OVERTIME] == 2);
    put("format.ini", "[season]\novertime = tie-otl\n[conferences]\nEastern = Northeast, Atlantic, Southeast\nWestern = Central, Northwest, Pacific\n[playoffs]\ndivision_spots = 1\nseeding = conference\n");
    assert(league_format(dir, 30, team_of, b, why, sizeof why) == 1 && b[SF_OVERTIME] == 1);
    put("format.ini", "[season]\novertime = sudden-death\n");
    assert(league_format(dir, 30, team_of, b, why, sizeof why) == -1 && strstr(why, "overtime"));
    /* the rows that come with the roster: format.ini [rules] rink, arenas, lines (-1 where it says nothing) */
    {
        int dots, hybrid, rink, arenas, lines;
        put("format.ini", "[rules]\nfaceoff_dots = 1\nicing = hybrid\nrink = modern ; today's\narenas = yes\nlines = 4\n");
        league_rules(dir, &dots, &hybrid);
        league_rules_more(dir, &rink, &arenas, &lines);
        assert(dots == 1 && hybrid == 1 && rink == 2 && arenas == 1 && lines == 1);
        put("format.ini", "[rules]\nrink = solid\narenas = 0\nlines = 3\n");
        league_rules_more(dir, &rink, &arenas, &lines);
        assert(rink == 1 && arenas == 0 && lines == 0);
        put("format.ini", "[rules]\nicing = touch\n[season]\nrink = modern\n");
        league_rules_more(dir, &rink, &arenas, &lines);
        assert(rink == -1 && arenas == -1 && lines == -1);
        drop("format.ini");
        league_rules_more(dir, &rink, &arenas, &lines);
        assert(rink == -1 && arenas == -1 && lines == -1);
    }
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    (void)!system(cmd);
    printf("leaguefmt: ok\n");
    return 0;
}
