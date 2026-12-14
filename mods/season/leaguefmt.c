/* A league's format as the LEAGUE=32 season's SeasonFormat bytes (mods/season/leaguefmt.h). The rules are NHL94Genesis
 * tools/league/rules.js's (readFormat, formatRules): a league that breaks one is refused here too, by name. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "leaguefmt.h"

#define MAX_CONF 2
#define MAX_DIV_CONF 3
#define MAX_DIV_TEAMS 8
#define NAME 32

struct div { char name[NAME]; int conf; int n; uint8_t team[MAX_DIV_TEAMS]; };
struct fmt {
    char conf[MAX_CONF][NAME];
    int confs;
    struct div div[SF_MAX_DIVISIONS];
    int divs;
    int games, overtime, spots, seeding, winners_first, reseed, series[4];
};

static void trim(char *s)
{
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    char *b = s;
    while (*b && isspace((unsigned char)*b)) b++;
    if (b != s) memmove(s, b, strlen(b) + 1);
}
static int same(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}
static int conf_of(struct fmt *f, const char *name)       /* (its number, made when new; -1 past MAX_CONF) */
{
    for (int c = 0; c < f->confs; c++) if (same(f->conf[c], name)) return c;
    if (f->confs == MAX_CONF) return -1;
    snprintf(f->conf[f->confs], NAME, "%s", name);
    return f->confs++;
}
static int div_of(struct fmt *f, const char *name)
{
    for (int d = 0; d < f->divs; d++) if (same(f->div[d].name, name)) return d;
    return -1;
}
#define BAD(...) do { snprintf(why, why_size, __VA_ARGS__); return -1; } while (0)

/* a String (the 68000 source's macro: its length word, its bytes, a 0 to make it even) of a title at x, y */
static unsigned title(uint8_t *o, const char *conf, const char *div)
{
    char c[24], d[16];
    size_t lc = strlen(conf), ld = strlen(div);
    if (lc <= 9) snprintf(c, sizeof c, "%s CONFERENCE", conf); else snprintf(c, sizeof c, "%.20s", conf);
    if (ld <= 9) snprintf(d, sizeof d, "%s DIV.", div); else snprintf(d, sizeof d, "%.14s", div);
    for (char *p = c; *p; p++) *p = (char)toupper((unsigned char)*p);
    for (char *p = d; *p; p++) *p = (char)toupper((unsigned char)*p);
    unsigned k = 2;
    o[k++] = 0xFF; o[k++] = 3; o[k++] = 6;
    for (int i = 0; i < 20; i++) o[k++] = (uint8_t)(i < (int)strlen(c) ? c[i] : ' ');
    o[k++] = 0xFF; o[k++] = 0x17; o[k++] = 6;
    for (int i = 0; i < 14; i++) o[k++] = (uint8_t)(i < (int)strlen(d) ? d[i] : ' ');
    if (k & 1) o[k++] = 0;
    o[0] = (uint8_t)(k >> 8); o[1] = (uint8_t)k;
    return k;
}

int league_format(const char *dir, int teams, int (*team_of)(const char *ab), uint8_t out[SF_BYTES], char *why, size_t why_size)
{
    return league_format_names(dir, teams, team_of, out, NULL, why, why_size);
}

int league_format_names(const char *dir, int teams, int (*team_of)(const char *ab), uint8_t out[SF_BYTES],
                        struct league_names *names, char *why, size_t why_size)
{
    struct fmt F;
    memset(&F, 0, sizeof F);
    F.games = 82; F.overtime = 0; F.spots = 3; F.seeding = 1; F.winners_first = 1; F.reseed = 0;
    for (int r = 0; r < 4; r++) F.series[r] = 7;
    char path[1200], line[512];
    if (why_size) why[0] = 0;
    if (teams < 2 || teams > 32) BAD("%d teams in the season: 2 to 32", teams);
    snprintf(path, sizeof path, "%s/format.ini", dir);
    FILE *fi = fopen(path, "r");
    snprintf(path, sizeof path, "%s/divisions.csv", dir);
    FILE *fd = fopen(path, "r");
    if (!fi && !fd) return 0;
    int named = 0;                                            /* ([conferences] names the divisions) */
    if (fi) {
        char sec[32] = "";
        while (fgets(line, sizeof line, fi)) {
            char *p = line;
            trim(p);
            if (!*p || *p == ';' || *p == '#') continue;
            if (*p == '[') { char *e = strchr(p, ']'); if (e) *e = 0; snprintf(sec, sizeof sec, "%.31s", p + 1); trim(sec); continue; }
            char *eq = strchr(p, '=');
            if (!eq) continue;
            *eq = 0;
            char *k = p, *v = eq + 1;
            char *cm = strpbrk(v, ";#");
            if (cm) *cm = 0;
            trim(k); trim(v);
            if (same(sec, "season")) {
                if (same(k, "games")) { F.games = atoi(v); if (F.games < 1 || F.games > 120) { fclose(fi); if (fd) fclose(fd); BAD("format.ini: games %s: 1 to 120", v); } }
                else if (same(k, "overtime")) {
                    F.overtime = same(v, "tie") ? 0 : same(v, "tie-otl") ? 1 : same(v, "shootout") ? 2 : -1;
                    if (F.overtime < 0) { fclose(fi); if (fd) fclose(fd); BAD("format.ini: overtime %s: tie, tie-otl or shootout", v); }
                }
            } else if (same(sec, "playoffs")) {
                if (same(k, "teams") && atoi(v) != 16) { fclose(fi); if (fd) fclose(fd); BAD("format.ini: playoffs teams %s: 16", v); }
                else if (same(k, "division_spots")) F.spots = atoi(v);
                else if (same(k, "seeding")) F.seeding = same(v, "conference") ? 0 : same(v, "division") ? 1 : same(v, "league") ? 2 : -1;
                else if (same(k, "division_winners_first")) F.winners_first = same(v, "yes") || same(v, "1") || same(v, "true") || same(v, "on");
                else if (same(k, "bracket")) F.reseed = same(v, "reseed") ? 1 : same(v, "fixed") ? 0 : -1;
                else if (same(k, "series")) {
                    int r = 0;
                    for (char *t = strtok(v, ", \t"); t && r < 5; t = strtok(NULL, ", \t")) { if (r < 4) F.series[r] = atoi(t); r++; }
                    if (r != 4) { fclose(fi); if (fd) fclose(fd); BAD("format.ini: series: 4 numbers, rounds 1 to 4"); }
                }
            } else if (same(sec, "conferences")) {
                int c = conf_of(&F, k);
                if (c < 0) { fclose(fi); if (fd) fclose(fd); BAD("format.ini: more than %d conferences", MAX_CONF); }
                for (char *t = strtok(v, ","); t; t = strtok(NULL, ",")) {
                    char nm[NAME];
                    snprintf(nm, sizeof nm, "%s", t);
                    trim(nm);
                    if (!*nm) continue;
                    if (div_of(&F, nm) >= 0 || F.divs == SF_MAX_DIVISIONS) { fclose(fi); if (fd) fclose(fd); BAD("format.ini: division %s twice, or more than %d", nm, SF_MAX_DIVISIONS); }
                    snprintf(F.div[F.divs].name, NAME, "%s", nm);
                    F.div[F.divs++].conf = c;
                    named = 1;
                }
            }
        }
        fclose(fi);
    }
    if (F.seeding < 0) { if (fd) fclose(fd); BAD("format.ini: seeding: conference, division or league"); }
    if (F.reseed < 0) { if (fd) fclose(fd); BAD("format.ini: bracket: fixed or reseed"); }
    for (int r = 0; r < 4; r++) if (F.series[r] != 1 && F.series[r] != 3 && F.series[r] != 5 && F.series[r] != 7) { if (fd) fclose(fd); BAD("format.ini: series: each 1, 3, 5 or 7"); }
    if (F.series[3] != 7 && F.series[3] != 1) { if (fd) fclose(fd); BAD("format.ini: the final (round 4): best of 7 or 1"); }
    if (!fd) BAD("divisions.csv: none (each team's division)");
    int kt = -1, kd = -1, kc = -1, first = 1;
    uint8_t placed[64] = { 0 };
    while (fgets(line, sizeof line, fd)) {
        char *cell[8];
        int nc = 0;
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#') continue;
        for (char *p = line; nc < 8;) { cell[nc++] = p; char *e = strchr(p, ','); if (!e) break; *e = 0; p = e + 1; }
        for (int i = 0; i < nc; i++) { trim(cell[i]); size_t l = strlen(cell[i]); if (l >= 2 && cell[i][0] == '"' && cell[i][l - 1] == '"') { cell[i][l - 1] = 0; cell[i]++; } }
        if (first) {
            first = 0;
            for (int i = 0; i < nc; i++) { if (same(cell[i], "team")) kt = i; else if (same(cell[i], "division")) kd = i; else if (same(cell[i], "conference")) kc = i; }
            if (kt < 0 || kd < 0) { fclose(fd); BAD("divisions.csv: no team or division column"); }
            continue;
        }
        if (kt >= nc || kd >= nc || !cell[kt][0]) continue;
        int t = team_of(cell[kt]);
        if (t < 0) { fclose(fd); BAD("divisions.csv: no team %s", cell[kt]); }
        if (t >= teams) { fclose(fd); BAD("divisions.csv: %s is not one of the %d teams in the season", cell[kt], teams); }
        if (placed[t]++) { fclose(fd); BAD("divisions.csv: %s twice", cell[kt]); }
        int d = div_of(&F, cell[kd]);
        if (d < 0) {
            if (named) { fclose(fd); BAD("divisions.csv: %s: division %s is not in format.ini's [conferences]", cell[kt], cell[kd]); }
            if (F.divs == SF_MAX_DIVISIONS) { fclose(fd); BAD("divisions.csv: more than %d divisions", SF_MAX_DIVISIONS); }
            const char *cn = kc >= 0 && kc < nc && cell[kc][0] ? cell[kc] : "League";
            if (same(cn, "west")) cn = "Western"; else if (same(cn, "east")) cn = "Eastern";   /* (the sets' own words before format.ini) */
            int c = conf_of(&F, cn);
            if (c < 0) { fclose(fd); BAD("divisions.csv: more than %d conferences", MAX_CONF); }
            d = F.divs++;
            snprintf(F.div[d].name, NAME, "%s", cell[kd]);
            F.div[d].conf = c;
        }
        if (F.div[d].n == MAX_DIV_TEAMS) { fclose(fd); BAD("divisions.csv: division %s has more than %d teams", F.div[d].name, MAX_DIV_TEAMS); }
        F.div[d].team[F.div[d].n++] = (uint8_t)t;
    }
    fclose(fd);
    for (int t = 0; t < teams; t++) if (!placed[t]) BAD("divisions.csv: team %d (one of the %d in the season) is in no division", t + 1, teams);
    int per[MAX_CONF] = { 0 }, conf_teams[MAX_CONF] = { 0 };
    for (int d = 0; d < F.divs; d++) {
        if (F.div[d].n < 2) BAD("division %s has %d teams: 2 at least", F.div[d].name, F.div[d].n);
        if (strlen(F.div[d].name) > 14) BAD("division %s: more than 14 letters", F.div[d].name);
        per[F.div[d].conf]++;
        conf_teams[F.div[d].conf] += F.div[d].n;
    }
    for (int c = 0; c < F.confs; c++) {
        if (!per[c]) BAD("conference %s has no divisions", F.conf[c]);
        if (per[c] > MAX_DIV_CONF) BAD("conference %s has %d divisions: %d at most", F.conf[c], per[c], MAX_DIV_CONF);
        if (strlen(F.conf[c]) > 20) BAD("conference %s: more than 20 letters", F.conf[c]);
    }
    if (F.seeding != 2) {
        if (F.confs != 2) BAD("seeding %s needs 2 conferences (1: seeding league)", F.seeding ? "division" : "conference");
        for (int c = 0; c < F.confs; c++) {
            if (conf_teams[c] < 8) BAD("conference %s has %d teams: its 8 playoff places need 8", F.conf[c], conf_teams[c]);
            if (F.spots * per[c] > 8 || F.spots < 0) BAD("division_spots %d: %s's divisions would take more than its 8 places", F.spots, F.conf[c]);
        }
    } else if (teams < 16) BAD("%d teams in the season: 16 playoff places need more", teams);
    if (F.seeding == 1) {
        if (per[0] != 2 || per[1] != 2) BAD("seeding division needs 2 conferences of 2 divisions");
        if (F.spots != 3 && F.spots != 4) BAD("seeding division: division_spots 3 or 4");
        F.reseed = 0;
    }
    /* SeasonFormat: the first conference's divisions, then the second's */
    memset(out, 0, SF_BYTES);
    if (names) {
        memset(names, 0, sizeof *names);
        for (int c = 0; c < F.confs; c++) snprintf(names->conf[c], sizeof names->conf[c], "%s", F.conf[c]);
    }
    out[SF_TEAMS] = (uint8_t)teams; out[SF_LAST] = (uint8_t)(teams - 1);
    out[SF_DIVISIONS] = (uint8_t)F.divs; out[SF_CONFDIVS] = (uint8_t)per[0];
    out[SF_SEEDING] = (uint8_t)F.seeding; out[SF_SPOTS] = (uint8_t)F.spots; out[SF_WINNERS_FIRST] = (uint8_t)(F.winners_first != 0);
    out[SF_RESEED] = (uint8_t)F.reseed; out[SF_GAMES] = (uint8_t)F.games; out[SF_CONFERENCES] = (uint8_t)F.confs;
    out[SF_OVERTIME] = (uint8_t)F.overtime;
    for (int r = 0; r < 4; r++) out[SF_WINS + r] = (uint8_t)((F.series[r] + 1) / 2);
    int g = 0;
    for (int c = 0; c < F.confs; c++)
        for (int d = 0; d < F.divs; d++) {
            if (F.div[d].conf != c) continue;
            uint8_t *o = out + SF_GROUPS + 9 * g;
            o[0] = (uint8_t)F.div[d].n;
            memcpy(o + 1, F.div[d].team, (size_t)F.div[d].n);
            title(out + SF_TITLES + SF_TITLE_ROOM * g, F.conf[c], F.div[d].name);
            if (names) { snprintf(names->div[g], sizeof names->div[g], "%s", F.div[d].name); names->div_conf[g] = (uint8_t)c; }
            g++;
        }
    return 1;
}

static void rules_read(const char *dir, int *dots, int *hybrid, int *rink, int *arenas, int *lines, int *ot)
{
    char path[1200], line[512], sec[32] = "";
    *dots = *hybrid = 0;
    *rink = *arenas = *lines = -1;
    *ot = 0;
    if (!dir || !*dir) return;
    snprintf(path, sizeof path, "%s/format.ini", dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        trim(p);
        if (!*p || *p == ';' || *p == '#') continue;
        if (*p == '[') { char *e = strchr(p, ']'); if (e) *e = 0; snprintf(sec, sizeof sec, "%.31s", p + 1); trim(sec); continue; }
        char *eq = strchr(p, '=');
        if (!eq || !same(sec, "rules")) continue;
        *eq = 0;
        char *k = p, *v = eq + 1, *cm = strpbrk(v, ";#");
        if (cm) *cm = 0;
        trim(k); trim(v);
        if (same(k, "faceoff_dots")) *dots = same(v, "1") || same(v, "yes") || same(v, "true") || same(v, "on");
        else if (same(k, "icing")) *hybrid = same(v, "hybrid");
        else if (same(k, "rink")) *rink = same(v, "modern") ? 2 : same(v, "solid") ? 1 : same(v, "cartridge") ? 0 : -1;
        else if (same(k, "arenas")) *arenas = same(v, "1") || same(v, "yes") || same(v, "true") || same(v, "on") ? 1 :
                                              same(v, "0") || same(v, "no") || same(v, "false") || same(v, "off") ? 0 : -1;
        else if (same(k, "lines")) *lines = same(v, "4") ? 1 : same(v, "3") ? 0 : -1;
        else if (same(k, "overtime_skaters")) *ot = same(v, "3") ? 2 : same(v, "4") ? 1 : 0;   /* (skaters a side: fewer than 5) */
    }
    fclose(f);
}
void league_rules(const char *dir, int *dots, int *hybrid) { int r, a, l, o; rules_read(dir, dots, hybrid, &r, &a, &l, &o); }
void league_rules_more(const char *dir, int *rink, int *arenas, int *lines) { int d, h, o; rules_read(dir, &d, &h, rink, arenas, lines, &o); }
int league_rules_ot(const char *dir) { int d, h, r, a, l, o; rules_read(dir, &d, &h, &r, &a, &l, &o); return o; }
