/* The season's teams from the roster set (src/rules.h RULE_SEASON). The season's code (mods/season/season_gen.c, season32_gen.c)
 * reads each team's record by TeamList, as the cartridge keeps them: its players (name, number, ratings), palettes, names,
 * lines, scouting bytes and goalie starts. With a roster set in use the port's teams are its tables (roster_team), not
 * the cartridge's, so the season would play the cartridge's players: here TeamList and the records it points to are made
 * from roster_team, in the cartridge's format (src/rosters.c rosters_read reads the same), at SEASON_TEAMS_AT past the
 * season's own addresses. A roster set of 32 teams plays the LEAGUE=32 season (34 teams: the all-star teams after). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rosters.h"
#include "symbols_gen.h"
#include "season.h"
#include "season32_gen.h"
#include "rules.h"
#include "rom.h"
#include "leaguefmt.h"

#define SEASON_TEAMS_AT 0xB80000u                         /* (a team's record: SEASON_TEAMS_AT + team * REC) */
#define REC 0x800u
#define TEAMS 34

static uint8_t recs[TEAMS][REC];
static uint8_t list[TEAMS * 4];                          /* (TeamList: each team's record's address) */
static int made;

static void make_schedule(void);
static void make_divisions(void);
static void make_blocks(void);
static void make_calart(void);
static int team_of(const char *ab);
static void w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static unsigned text(uint8_t *p, const struct RosterText *t)   /* (a String: its length word, its bytes; the size) */
{
    unsigned n = (unsigned)t->s[0] << 8 | t->s[1];
    if (n < 2) { w16(p, 2); return 2; }
    if (n > RS_TEXT) n = RS_TEXT;
    memcpy(p, t->s, n);
    return n;
}
static void make(void)
{
    memset(recs, 0, sizeof recs);
    for (unsigned t = 0; t < TEAMS; t++) {
        uint32_t at = SEASON_TEAMS_AT + REC * t;
        list[4 * t] = (uint8_t)(at >> 24); list[4 * t + 1] = (uint8_t)(at >> 16); list[4 * t + 2] = (uint8_t)(at >> 8); list[4 * t + 3] = (uint8_t)at;
        /* (a team past the set's, in a league of fewer than 32: a record with no players, as the season reads every
         * team's 34 records at a new season) */
        static const struct RosterTeam none;
        const struct RosterTeam *T = t < rosters.teams && t < ROSTERS_MAX ? &roster_team[t] : &none;
        uint8_t *r = recs[t];
        unsigned o = 12;
        w16(r, o);                                       /* +0 the players: name, number, 7 rating bytes; a word 2 after */
        for (unsigned k = 0; k < T->players && k < RS_ROSTER; k++) {
            const struct RosterPlayer *P = &T->player[k];
            o += text(r + o, &P->name);
            r[o++] = P->number;
            for (int i = 0; i < 7; i++) r[o++] = (uint8_t)(P->rating[2 * i] << 4 | (P->rating[2 * i + 1] & 15));
        }
        w16(r + o, 2); o += 2;
        w16(r + 2, o);                                   /* +2 the home and away palettes */
        for (int j = 0; j < 2; j++) for (int k = 0; k < 16; k++) { w16(r + o, T->colours[j][k]); o += 2; }
        w16(r + 4, o);                                   /* +4 city, abbreviation, nickname, arena */
        o += text(r + o, &T->city); o += text(r + o, &T->abbr); o += text(r + o, &T->nickname); o += text(r + o, &T->arena);
        w16(r + 6, o);                                   /* +6 the line sets */
        memcpy(r + o, T->lines, sizeof T->lines); o += sizeof T->lines;
        w16(r + 8, o);                                   /* +8 the scouting bytes (.sr) */
        r[o++] = (uint8_t)(T->offense << 4 | (T->defense & 15));
        r[o++] = (uint8_t)(T->pk << 4 | (T->pp & 15));
        r[o++] = (uint8_t)(T->home << 4 | (T->away & 15));
        r[o++] = (uint8_t)(T->forwards << 4 | (T->defensemen & 15));
        w16(r + 10, o);                                  /* +10 the goalies' starts (.sodds) */
        w16(r + o, T->starts); o += 2;
    }
    made = 1;
    make_schedule();
    make_divisions();
    make_blocks();
    make_calart();
    if (getenv("NHL94_TEST_SEASONTEAMS"))           /* (test aid: what the season is given) */
        for (unsigned t = 0; t < TEAMS && t < rosters.teams; t++)
            fprintf(stderr, "season team %u: %.*s %u players, starts %04X, lines %02X\n", t, (int)roster_team[t].abbr.s[1] - 2, roster_team[t].abbr.s + 2,
                    roster_team[t].players, roster_team[t].starts, roster_team[t].lines[0][0]);
}

/* The roster set's schedule (its folder's schedule.csv: date,away,home, every regular-season game in date order) as
 * the season keeps it (src/season/schedule94.asm): a day count, then each calendar day from the first game's to the
 * last's: its game count and each game's home and away team. The LEAGUE=32 season has room for it at SeasonSchedule
 * and wraps its scans at SeasonScheduleEndAt. */
extern const char *rosters_dir(void) __attribute__((weak));   /* (native/rosters.c, where the host has roster sets) */
static uint8_t sched[0x1000], sched_end[4];
static int sched_ok;
static int team_of(const char *ab)
{
    for (unsigned t = 0; t < rosters.teams && t < ROSTERS_MAX; t++) {
        const struct RosterText *a = &roster_team[t].abbr;
        unsigned n = ((unsigned)a->s[0] << 8 | a->s[1]) - 2;
        if (strlen(ab) == n && !memcmp(ab, a->s + 2, n)) return (int)t;
        if (n && a->s[2 + n - 1] == 0 && strlen(ab) == n - 1 && !memcmp(ab, a->s + 2, n - 1)) return (int)t;   /* (made even with a 0) */
    }
    return -1;
}
static long day_no(int y, int m, int d)                  /* (days since a fixed day: a calendar day's number) */
{
    if (m < 3) { y--; m += 12; }
    return 365L * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d;
}
/* The season's dates (LEAGUE=32: src/season/season94.asm SeasonCalendar, seasonstandcal94.asm CalendarFirstXTbl and
 * CalendarFirstDayTbl), September through June of the schedule's first year: schedule day 0 counted from September 1,
 * its month, each month's days - 1, the column of its 1st (Sunday $A, 3 a day) and the schedule day of its 1st */
static uint8_t cal[14], cal_x[20], cal_d[20];
static int cal_ok;
static void make_calendar(int y, long first)
{
    long sep1 = day_no(y, 9, 1);
    if (first < sep1) sep1 = day_no(--y, 9, 1);
    long base = first - sep1;
    if (base > 255) return;
    cal[0] = (uint8_t)base;
    cal[1] = 0;
    for (int k = 0; k < 10; k++) {
        int m = 9 + k, yy = y;
        if (m > 12) { m -= 12; yy++; }
        long start = day_no(yy, m, 1), next = m == 12 ? day_no(yy + 1, 1, 1) : day_no(yy, m + 1, 1);
        cal[2 + k] = (uint8_t)(next - start - 1);
        if (first >= start) cal[1] = (uint8_t)k;
        w16(cal_x + 2 * k, 0xA + 3 * (unsigned)((start + 2) % 7));
        w16(cal_d + 2 * k, (unsigned)(uint16_t)(int16_t)(start - sep1 - base));
    }
    cal[12] = 0xFF; cal[13] = 0;
    cal_ok = 1;
}
static void make_schedule(void)
{
    sched_ok = 0;
    cal_ok = 0;
    if (!rosters_dir || !rosters_dir() || !rosters_dir()[0]) return;
    char path[1200];
    snprintf(path, sizeof path, "%s/schedule.csv", rosters_dir());
    FILE *f = fopen(path, "r");
    if (!f) return;
    static struct { long day; uint8_t h, a; } gm[2048];
    int n = 0, y0 = 0;
    char line[200];
    while (fgets(line, sizeof line, f) && n < 2048) {
        int y, mo, d;
        char a[16], h[16];
        if (sscanf(line, "%d-%d-%d,%15[^,],%15[^,\r\n]", &y, &mo, &d, a, h) != 5) continue;
        int ta = team_of(a), th = team_of(h);
        if (ta < 0 || th < 0) { fprintf(stderr, "%s: no team %s or %s in the roster set\n", path, a, h); fclose(f); return; }
        if (!n) y0 = y;
        gm[n].day = day_no(y, mo, d); gm[n].h = (uint8_t)th; gm[n].a = (uint8_t)ta; n++;
    }
    fclose(f);
    if (!n) return;
    long first = gm[0].day, last = gm[n - 1].day;
    if (last - first + 1 > 255) { fprintf(stderr, "%s: more than 255 days\n", path); return; }
    memset(sched, 0, sizeof sched);
    unsigned o = 0;
    sched[o++] = (uint8_t)(last - first + 1);
    int k = 0;
    for (long day = first; day <= last; day++) {
        unsigned at = o++;
        uint8_t c = 0;
        for (; k < n && gm[k].day == day; k++, c++) {
            if (o + 2 > sizeof sched) { fprintf(stderr, "%s: too many games\n", path); return; }
            sched[o++] = gm[k].h; sched[o++] = gm[k].a;
        }
        sched[at] = c;
    }
    uint32_t end = SD32_SeasonSchedule + o;
    sched_end[0] = (uint8_t)(end >> 24); sched_end[1] = (uint8_t)(end >> 16); sched_end[2] = (uint8_t)(end >> 8); sched_end[3] = (uint8_t)end;
    sched_ok = 1;
    make_calendar(y0, first);
}

/* The roster set's format (its folder's format.ini and divisions.csv, mods/season/leaguefmt.c) as the LEAGUE=32 season's
 * SeasonFormat: the teams in the season, its divisions and their standings titles, the playoff format. Without them, or
 * when they break a rule (said on stderr): the build's own, today's NHL. */
static uint8_t format[SF_BYTES];
static struct league_names format_names;
static int format_ok;
static void make_divisions(void)
{
    format_ok = 0;
    if (!rosters_dir || !rosters_dir() || !rosters_dir()[0]) return;
    char why[300];
    int r = league_format_names(rosters_dir(), rosters.playoff_teams < 32 ? rosters.playoff_teams : 32, team_of, format, &format_names,
                                why, sizeof why);
    if (r < 0) fprintf(stderr, "season: %s: %s (the season plays today's NHL format)\n", rosters_dir(), why);
    format_ok = r > 0;
}
/* the names of the season's conference c and division (standings group) g, as the league spells them (NULL: the season's
 * own format, no league's) */
const char *season_conf_name(int c)
{
    if (!made) make();
    return format_ok && c >= 0 && c < 2 && format_names.conf[c][0] ? format_names.conf[c] : NULL;
}
const char *season_div_name(int g)
{
    if (!made) make();
    return format_ok && g >= 0 && g < SF_MAX_DIVISIONS && format_names.div[g][0] ? format_names.div[g] : NULL;
}
/* the league's overtime (SeasonFormat+SFOvertime; the LEAGUE=32 season only): 0 a tie, 2 a 5:00 overtime and a shootout */
int season_overtime(void)
{
    if (season_league != 32) return 0;
    if (!made) make();
    return format_ok ? format[SF_OVERTIME] : 0;
}
/* the roster set's season format reads (the LEAGUE=32 season, any team count up to 32, plays it) */
int season_format_ok(void)
{
    if (!rosters_dir || !rosters_dir() || !rosters_dir()[0] || rosters.playoff_teams > 32) return 0;
    char why[300];
    uint8_t b[SF_BYTES];
    return league_format(rosters_dir(), rosters.playoff_teams, team_of, b, why, sizeof why) > 0;
}

/* with a roster set in use: the season's TeamList and its records (NULL: the cartridge's own) */
/* The team banners. The season's code draws team t's banner as frame t of Teamblocksmap, the cartridge's own; a roster
 * set keeps its banners in a Teamblocksmap of its own (native/rosters.c put_banners), each team's at frame
 * rosters.block[t], and those of its own past the room of the playoff screen's apart (block_tiles). So the season reads
 * one made here, at SEASON_BLOCKS_AT: the set's tiles (and the missing teams' own after them), its map rows by team. */
#define SEASON_BLOCKS_AT 0xBA0000u
static uint8_t blk[10 + 32 * 2048 + 8 + 2 * 22 * TEAMS];
static uint32_t blk_n;
static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)rd16(p) << 16 | rd16(p + 2); }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v & 0xFFFF); }
static void make_blocks(void)
{
    blk_n = 0;
    uint32_t src = RS(Teamblocksmap);
    const uint8_t *s = rom_ptr(src);
    uint32_t map = src + rd32(s + 4);
    unsigned count = rd16(s + 8), w = rd16(rom_ptr(map)), h = rd16(rom_ptr(map + 2));
    unsigned n = rosters.teams < TEAMS ? rosters.teams : TEAMS, extra = 0;
    if (w != 11 || count > 2048 || !n) return;
    w32(blk, src + rd32(s) - SEASON_BLOCKS_AT);          /* +0 its palette (the set's, where it is) */
    memcpy(blk + 10, s + 10, 32u * count);              /* +8 the tiles: the set's, then the missing ones */
    uint8_t words[TEAMS][22 * 2];
    for (unsigned t = 0; t < TEAMS; t++) {
        unsigned b = t < n ? rosters_block(t) : rosters_block(0);
        if (2 * b + 1 >= h) b = 0;
        const uint8_t *m = rom_ptr(map + 4 + 2u * 22 * b);
        int missing = 0;
        for (int i = 0; i < 22; i++) missing |= (rd16(m + 2 * i) & 0x7FF) >= count;
        if (missing && t < n && t < ROSTERS_MAX && rosters.block_tiles[t] && count + extra + 22 <= 2048) {
            memcpy(blk + 10 + 32u * (count + extra), rom_ptr(rosters.block_tiles[t]), 22 * 32);
            for (int i = 0; i < 22; i++) w16(words[t] + 2 * i, (rd16(m + 2 * i) & 0xF800) | (count + extra + (unsigned)i));
            extra += 22;
        } else memcpy(words[t], m, sizeof words[t]);
    }
    w16(blk + 8, count + extra);
    uint32_t o = 10 + 32u * (count + extra);
    o = (o + 1) & ~1u;
    w32(blk + 4, o);                                     /* +4 the map: 11 wide, two rows a team */
    w16(blk + o, 11); w16(blk + o + 2, 2 * TEAMS); o += 4;
    for (unsigned t = 0; t < TEAMS; t++) { memcpy(blk + o, words[t], sizeof words[t]); o += sizeof words[t]; }
    blk_n = o;
}
/* The calendar's opponents (the set's abbreviations, a row a team) and month names (September through June) */
#define SEASON_ART_AT 0xBB0000u
static uint8_t opp[0x4000], mon[0x4000];
static uint32_t opp_n, mon_n;
static uint8_t frames[10];
static void make_calart(void)
{
    opp_n = mon_n = 0;
    if (season_league != 32) return;
    static char ab[TEAMS][8];
    const char *text[TEAMS];
    for (unsigned t = 0; t < TEAMS; t++) {
        text[t] = NULL;
        if (t >= rosters.teams || t >= ROSTERS_MAX) continue;
        const uint8_t *p = roster_team[t].abbr.s;
        unsigned n = (unsigned)p[0] << 8 | p[1], k = 0;
        for (unsigned i = 2; i < n && i < RS_TEXT && k < 4; i++) if (p[i] > ' ') ab[t][k++] = (char)(p[i] >= 'a' && p[i] <= 'z' ? p[i] - 32 : p[i]);
        ab[t][k] = 0;
        text[t] = ab[t];
    }
    const uint8_t *src = season_pic_bytes(SD32_CalOpponentMap);
    opp_n = calart_make(0, src, 0x1000, text, TEAMS, opp, sizeof opp);
    static const char *const month[10] = { "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER", "JANUARY", "FEBRUARY", "MARCH",
                                           "APRIL", "MAY", "JUNE" };
    src = season_pic_bytes(SD32_CalMonthMap);
    mon_n = calart_make(1, src, 0x1000, month, 10, mon, sizeof mon);
    for (int k = 0; k < 10; k++) frames[k] = mon_n ? (uint8_t)k : (uint8_t)(k >= 1 && k <= 7 ? k - 1 : 0xFF);
}
uint32_t season_subst(int k, uint32_t base, uint32_t off)
{
    if (!RULE(RULE_SEASON) || (season_league != 32 && roster_team[0].data < RS_DATA(0))) return base + off;
    if (!made) make();
    if (k == 0 && blk_n) return SEASON_BLOCKS_AT + off;
    if (k == 1 && opp_n) return SEASON_ART_AT + off;
    if (k == 2 && mon_n) return SEASON_ART_AT + 0x4000 + off;
    return base + off;
}

const uint8_t *season_teams_far(uint32_t a)
{
    if (!RULE(RULE_SEASON) || (season_league != 32 && roster_team[0].data < RS_DATA(0))) return NULL;   /* (the cartridge's teams: its own) */
    if (a >= SYM_TeamList && a < SYM_TeamList + sizeof list) {
        if (!made) make();
        return list + (a - SYM_TeamList);
    }
    if (season_league == 32 && a >= SD32_SeasonSchedule && a < SD32_SeasonSchedule + sizeof sched + 4) {
        if (!made) make();
        if (!sched_ok) return NULL;
        if (a >= SD32_SeasonScheduleEndAt && a < SD32_SeasonScheduleEndAt + 4) return sched_end + (a - SD32_SeasonScheduleEndAt);
        if (a < SD32_SeasonSchedule + sizeof sched) return sched + (a - SD32_SeasonSchedule);
    }
    if (season_league == 32) {
        static const uint32_t at[3] = { SD32_SeasonDayBase, SD32_CalendarFirstXTbl, SD32_CalendarFirstDayTbl };
        static uint8_t *const tb[3] = { cal, cal_x, cal_d };
        static const unsigned sz[3] = { sizeof cal, sizeof cal_x, sizeof cal_d };
        for (int k = 0; k < 3; k++)
            if (a >= at[k] && a < at[k] + sz[k]) { if (!made) make(); return sched_ok && cal_ok ? tb[k] + (a - at[k]) : NULL; }
    }
#ifdef SD32_SeasonFormat
    if (season_league == 32 && a >= SD32_SeasonFormat && a < SD32_SeasonFormat + SF_BYTES) {
        if (!made) make();
        return format_ok ? format + (a - SD32_SeasonFormat) : NULL;
    }
#endif
    if (a >= SEASON_BLOCKS_AT && a < SEASON_BLOCKS_AT + blk_n) return blk + (a - SEASON_BLOCKS_AT);
    if (a >= SEASON_ART_AT && a < SEASON_ART_AT + opp_n) return opp + (a - SEASON_ART_AT);
    if (a >= SEASON_ART_AT + 0x4000 && a < SEASON_ART_AT + 0x4000 + mon_n) return mon + (a - SEASON_ART_AT - 0x4000);
    if (season_league == 32 && a >= SD32_CalMonthFrames && a < SD32_CalMonthFrames + sizeof frames) { if (!made) make(); return frames + (a - SD32_CalMonthFrames); }
    if (a >= SEASON_TEAMS_AT && a < SEASON_TEAMS_AT + REC * TEAMS) {
        if (!made) make();
        return recs[(a - SEASON_TEAMS_AT) / REC] + (a - SEASON_TEAMS_AT) % REC;
    }
    return NULL;
}
void season_teams_power_on(void) { made = 0; }
