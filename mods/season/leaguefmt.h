/* A league's format (its folder's format.ini and divisions.csv, docs/ROSTERS.md "format.ini") as the LEAGUE=32 season's
 * SeasonFormat bytes (the 68000 source's mods/season/src/season/season_work_ram.inc SF*, season_divisions.inc): the teams
 * in the season, its divisions and their standings titles, and the playoff format. Read by the season (mods/season/season_teams.c)
 * and by tools/romleague.c (the expansion build's league.inc LgSeasonFormat). */
#ifndef LEAGUEFMT_H
#define LEAGUEFMT_H
#include <stddef.h>
#include <stdint.h>

#define SF_TEAMS 0
#define SF_LAST 1
#define SF_DIVISIONS 2
#define SF_CONFDIVS 3
#define SF_SEEDING 4                  /* 0 the top 8 of each conference, 1 division brackets, 2 the top 16 of the league */
#define SF_SPOTS 5
#define SF_WINNERS_FIRST 6
#define SF_RESEED 7
#define SF_GAMES 8
#define SF_CONFERENCES 9
#define SF_WINS 0x0A                  /* 4 bytes: wins a series needs, rounds 1-4 */
#define SF_GROUPS 0x0E                /* 6 x (count, 8 teams) */
#define SF_TITLES 0x44                /* 6 Strings, SF_TITLE_ROOM bytes each */
#define SF_TITLE_ROOM 44
#define SF_OVERTIME (SF_TITLES + 6 * SF_TITLE_ROOM)   /* [season] overtime: 0 tie (the cartridge's 10:00), 2 shootout (5:00, then 3 rounds) */
#define SF_BYTES (SF_OVERTIME + 2)                  /* (and a spare byte) */
#define SF_MAX_DIVISIONS 6

/* The format of the league in dir for its first `teams` teams (the season's: rosters.ini playoff_teams), each named by
 * team_of(abbreviation) -> its number (-1 none), as SeasonFormat's bytes. 1 made; 0 the folder has neither format.ini nor
 * divisions.csv (the season's own, today's NHL, then); -1 it breaks a rule (why says which). */
int league_format(const char *dir, int teams, int (*team_of)(const char *ab), uint8_t out[SF_BYTES], char *why, size_t why_size);

/* the names as format.ini or divisions.csv spells them, in SeasonFormat's order: conf[c] (conferences, 1 or 2), div[g] and
 * the conference div_conf[g] it is in (the standings' groups) */
struct league_names { char conf[2][24]; char div[SF_MAX_DIVISIONS][16]; uint8_t div_conf[SF_MAX_DIVISIONS]; };
int league_format_names(const char *dir, int teams, int (*team_of)(const char *ab), uint8_t out[SF_BYTES],
                        struct league_names *names, char *why, size_t why_size);

/* a league's rules (format.ini [rules]: faceoff_dots 0/1, icing touch/hybrid, tools/league/rules.js's readFormat): *dots 1
 * for faceoffs on the nine dots, *hybrid 1 for hybrid icing; both 0 with no format.ini or no [rules] (the cartridge's) */
void league_rules(const char *dir, int *dots, int *hybrid);
/* what else comes with the roster (format.ini [rules] rink cartridge/solid/modern, arenas 0/1, lines 3/4: the ROM's rink-solid,
 * rink-modern, arenas and fourlines mods): *rink 0 cartridge, 1 solid, 2 modern; *arenas 0/1; *lines 0 three, 1 four. Each -1
 * where the league does not say (the League's row then plays the cartridge's) */
void league_rules_more(const char *dir, int *rink, int *arenas, int *lines);
/* format.ini [rules] overtime_skaters (3, 4 or 5 a side): skaters fewer than 5 (RULE_LEAGUE_OT: 0, 1, 2) */
int league_rules_ot(const char *dir);

#endif
