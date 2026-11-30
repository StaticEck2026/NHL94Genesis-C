/* New Olympic Tournament (Abdul 2026-11-28: "Olympics teams shouldn't be in playoffs, but you should be able to
 * do New Olympic Tournament"; 2026-11-29: it follows the Olympic format). The Game page's "Olympic tournament" row
 * (Off / On): with a roster set that has the 2026 Olympic men's teams (past its playoff teams, by abbreviation), the
 * setup menu's Play Mode gains New Tournament (after Shootout; New Playoffs stays the NHL's), Team 1 one of the
 * countries. The tournament is the 2026 one's format, every game a single game:
 *
 *  - the group stage: three groups of four (the 2026 draw: A Canada, Switzerland, Czechia, France; B Finland, Sweden,
 *    Slovakia, Italy; C USA, Germany, Latvia, Denmark), each team playing the other three once; 3 points a win in
 *    regulation, 2 a win in overtime, 1 a loss in overtime, 0 a loss in regulation;
 *  - the twelve seeded 1 to 12 on the groups (points, goal difference, goals, then the team's rating; the real rules'
 *    group places first are left out);
 *  - qualification: 5 v 12, 6 v 11, 7 v 10, 8 v 9 (the top four have a bye);
 *  - quarterfinals: 1 v 8/9, 2 v 7/10, 3 v 6/11, 4 v 5/12; semifinals: the 1 and 4 quarters, the 2 and 3;
 *  - the bronze medal game (the semifinals' losers) and the gold medal game.
 *
 * The player's team plays its games; the others are decided at random by the teams' ratings (TeamRatings). A team out
 * of the tournament sees the rest decided and the medals. Before and after each game a page of its own (in place of
 * the playoff tree, which shows the NHL's): the group tables, or the knockout rounds, Left / Right for the other, the
 * countries' flags in full colour beside their names and a gold medal by the title (olympics_present).
 *
 * The game's code only calls the hooks (src/setup.c: new_playoffs_hook after NewPO, playoff_resolve_hook in EncodePW in
 * place of ResolveGames, playoff_screen_hook at PlayoffScreen), NULL unless the window sets them. Each game is put into
 * the playoff tree as the cartridge plays one: the tree's row (the roster set's last draw, put back when the row is
 * off) holds the game's two teams so that round 3 of the tree (gamelevel 2: no ticker of the other games, and never
 * the Stanley Cup's presentation) pairs them, best of one; the cartridge's save RAM keeps the tree as for its playoffs
 * (Continue Playoffs), and the tournament itself is kept in a small file beside the setup options (olympics_use). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "rosters.h"
#include "native.h"
#include "hal.h"
#include "symbols_gen.h"

static const char *const nation[OLYMPICS_NATIONS] = { "CAN", "USA", "SWE", "FIN", "CZE", "SUI", "GER", "SVK", "LAT", "DEN", "ITA", "FRA" };
static const int8_t group_of[OLYMPICS_NATIONS] = { 0, 2, 1, 1, 0, 0, 2, 1, 2, 2, 1, 0 };   /* (the 2026 draw, in the list's order) */
static int chosen;                                        /* the Game page's row: 0 off, else on */
static uint8_t keep_row[16];                              /* (the roster set's last draw, while the tournament has it) */
static int kept = -1;                                     /* (its row: -1 none kept) */
static int picked = -1;                                   /* (Team 1's country on the setup menu: NewPO's tree has put an NHL team in Team 1 by the time the hook runs) */
static char save_path[1100];                              /* (the tournament's file; empty: not kept) */

enum { NONE, GROUPS, QUAL, QUARTERS, SEMIS, MEDALS, DONE };
struct game { uint8_t a, b, ga, gb, ot, played; };        /* (a the home team) */
static struct {
    int phase, round, me;
    uint8_t grp[12];                                      /* the groups' teams: A's four, B's, C's */
    struct game gg[3][6];                                 /* the group games by round: A's two, B's, C's */
    uint8_t seed[12];
    struct game ko[4][4];                                 /* qualification, quarterfinals, semifinals, the medals (bronze, gold) */
} T;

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
static int nation_of(int t) { for (int k = 0; k < OLYMPICS_NATIONS; k++) if (t >= 0 && team_of(k) == t) return k; return -1; }
static int all_there(void) { for (int k = 0; k < OLYMPICS_NATIONS; k++) if (team_of(k) < 0) return 0; return 1; }

static void text_of(const struct RosterText *x, char *out, size_t n)
{
    unsigned len = (unsigned)(x->s[0] << 8 | x->s[1]), i = 0;
    for (; i + 2 < len && i + 1 < n && x->s[2 + i]; i++) out[i] = (char)x->s[2 + i];
    out[i] = 0;
}
static void name_of(int t, char *out, size_t n) { text_of(&rosters_team((uint16_t)t)->city, out, n); }
static void abbr_of(int t, char *out, size_t n) { text_of(&rosters_team((uint16_t)t)->abbr, out, n); }
static int rating(int t) { return rosters_team((uint16_t)t)->rating; }

/* ---- the tournament ---------------------------------------------------------------------------------------------------- */

static const int8_t sched[3][2][2] = { { { 0, 1 }, { 2, 3 } }, { { 2, 0 }, { 1, 3 } }, { { 0, 3 }, { 1, 2 } } };   /* (each round's two games of a group: home, away) */

struct row { int t, gp, w, otw, otl, l, gf, ga, pts; };
static void table(int grp, struct row r[4])
{
    for (int i = 0; i < 4; i++) { memset(&r[i], 0, sizeof r[i]); r[i].t = T.grp[grp * 4 + i]; }
    for (int rd = 0; rd < 3; rd++)
        for (int k = 0; k < 2; k++) {
            const struct game *x = &T.gg[rd][grp * 2 + k];
            if (!x->played) continue;
            for (int i = 0; i < 4; i++) {
                int us, them;
                if (r[i].t == x->a) { us = x->ga; them = x->gb; } else if (r[i].t == x->b) { us = x->gb; them = x->ga; } else continue;
                r[i].gp++; r[i].gf += us; r[i].ga += them;
                if (us > them) { if (x->ot) { r[i].otw++; r[i].pts += 2; } else { r[i].w++; r[i].pts += 3; } }
                else if (x->ot) { r[i].otl++; r[i].pts += 1; } else r[i].l++;
            }
        }
    for (int i = 1; i < 4; i++)                           /* (insertion: stable) */
        for (int j = i; j > 0; j--) {
            const struct row *p = &r[j - 1], *q = &r[j];
            int better = q->pts != p->pts ? q->pts > p->pts : q->gf - q->ga != p->gf - p->ga ? q->gf - q->ga > p->gf - p->ga
                       : q->gf != p->gf ? q->gf > p->gf : rating(q->t) > rating(p->t);
            if (!better) break;
            struct row x = r[j]; r[j] = r[j - 1]; r[j - 1] = x;
        }
}

static void seeding(void)
{
    struct row all[12];
    for (int grp = 0; grp < 3; grp++) table(grp, all + grp * 4);
    for (int i = 1; i < 12; i++)
        for (int j = i; j > 0; j--) {
            const struct row *p = &all[j - 1], *q = &all[j];
            int better = q->pts != p->pts ? q->pts > p->pts : q->gf - q->ga != p->gf - p->ga ? q->gf - q->ga > p->gf - p->ga
                       : q->gf != p->gf ? q->gf > p->gf : rating(q->t) > rating(p->t);
            if (!better) break;
            struct row x = all[j]; all[j] = all[j - 1]; all[j - 1] = x;
        }
    for (int i = 0; i < 12; i++) T.seed[i] = (uint8_t)all[i].t;
}
static int seed_of(int t) { for (int i = 0; i < 12; i++) if (T.seed[i] == t) return i; return 12; }

static struct game pair(int s, int t)                     /* (the better seed at home) */
{
    struct game x = { 0 };
    if (seed_of(s) <= seed_of(t)) { x.a = (uint8_t)s; x.b = (uint8_t)t; } else { x.a = (uint8_t)t; x.b = (uint8_t)s; }
    return x;
}
static int winner(const struct game *x) { return x->ga > x->gb ? x->a : x->b; }
static int loser(const struct game *x) { return x->ga > x->gb ? x->b : x->a; }

/* this round's games: -> their count */
static int round_games(struct game **r)
{
    switch (T.phase) {
    case GROUPS: *r = T.gg[T.round]; return 6;
    case QUAL: *r = T.ko[0]; return 4;
    case QUARTERS: *r = T.ko[1]; return 4;
    case SEMIS: *r = T.ko[2]; return 2;
    case MEDALS: *r = T.ko[3]; return 2;
    default: *r = NULL; return 0;
    }
}

/* the player's game of this round not yet played, or NULL */
static struct game *mine(void)
{
    struct game *r;
    int n = round_games(&r);
    for (int i = 0; i < n; i++) if (!r[i].played && (r[i].a == T.me || r[i].b == T.me)) return &r[i];
    return NULL;
}

/* a game decided at random by the teams' ratings (the home team a little the better) */
static void decide(struct game *x)
{
    int p = 50 + (rating(x->a) + 4 - rating(x->b)) / 2;
    if (p < 12) p = 12;
    if (p > 88) p = 88;
    int home = (int)randomd0(100) < p;
    int ot = (int)randomd0(100) < 22;
    int lo = (int)randomd0(4), hi = ot ? lo + 1 : lo + 1 + (int)randomd0(3);
    x->ga = (uint8_t)(home ? hi : lo);
    x->gb = (uint8_t)(home ? lo : hi);
    x->ot = (uint8_t)ot;
    x->played = 1;
}

/* the next round from this one's results */
static void next_round(void)
{
    struct game *q = T.ko[0], *f = T.ko[1], *s = T.ko[2];
    switch (T.phase) {
    case GROUPS:
        if (++T.round < 3) return;
        seeding();
        T.phase = QUAL;
        for (int i = 0; i < 4; i++) T.ko[0][i] = pair(T.seed[4 + i], T.seed[11 - i]);   /* 5 v 12, 6 v 11, 7 v 10, 8 v 9 */
        return;
    case QUAL:
        T.phase = QUARTERS;
        f[0] = pair(T.seed[0], winner(&q[3]));            /* 1 v 8/9 */
        f[1] = pair(T.seed[3], winner(&q[0]));            /* 4 v 5/12 */
        f[2] = pair(T.seed[1], winner(&q[2]));            /* 2 v 7/10 */
        f[3] = pair(T.seed[2], winner(&q[1]));            /* 3 v 6/11 */
        return;
    case QUARTERS:
        T.phase = SEMIS;
        s[0] = pair(winner(&f[0]), winner(&f[1]));
        s[1] = pair(winner(&f[2]), winner(&f[3]));
        return;
    case SEMIS:
        T.phase = MEDALS;
        T.ko[3][0] = pair(loser(&s[0]), loser(&s[1]));     /* bronze */
        T.ko[3][1] = pair(winner(&s[0]), winner(&s[1]));   /* gold */
        return;
    default:
        T.phase = DONE;
    }
}

/* on until the player's next game (or the end): the rounds without it decided */
static void advance(void)
{
    while (T.phase != NONE && T.phase != DONE && !mine()) {
        struct game *r;
        int n = round_games(&r);
        for (int i = 0; i < n; i++) if (!r[i].played) decide(&r[i]);
        next_round();
    }
}

/* the player's next game into the playoff tree: round 3 of the tree (gamelevel 2) pairs row 0 (the visitors) with row 4 (home) */
static void stage(void)
{
    struct game *x = mine();
    if (!x || kept < 0) return;
    uint8_t *row = roster_seats[kept];
    int fill = 0;
    for (int i = 0; i < 16; i++) {
        if (i == 0) { row[i] = x->b; continue; }
        if (i == 4) { row[i] = x->a; continue; }
        while (T.grp[fill % 12] == x->a || T.grp[fill % 12] == x->b) fill++;
        row[i] = T.grp[fill++ % 12];
    }
    g.postarts = (uint16_t)kept;
    g.gamelevel = 2;
    g.bosgames = 7;
    g.WinBits = 0;
    g.potreeteam = x->a == T.me ? 4 : 0;
    for (int n = 0; n < 8; n++) {                         /* (the tree's other pair is no game: never on the ticker, its series over) */
        g.matchups[n].gspotwins = n ? 4 : 0;
        g.matchups[n].gspobwins = 0;
        if (n) g.matchups[n].gsflags |= MU_SERIES_OVER; else g.matchups[n].gsflags &= (uint8_t)~MU_SERIES_OVER;
    }
}

/* ---- the tournament kept between runs ---------------------------------------------------------------------------------- */

static void save(void)
{
    if (!save_path[0]) return;
    FILE *f = fopen(save_path, "w");
    if (!f) return;
    char a[16];
    fprintf(f, "# the Olympic tournament in progress (native/olympics.c): teams by abbreviation\nphase=%d\nround=%d\n", T.phase, T.round);
    abbr_of(T.me, a, sizeof a); fprintf(f, "me=%s\ngroups=", a);
    for (int i = 0; i < 12; i++) { abbr_of(T.grp[i], a, sizeof a); fprintf(f, "%s%s", i ? " " : "", a); }
    fprintf(f, "\nseeds=");
    for (int i = 0; i < 12; i++) { abbr_of(T.seed[i], a, sizeof a); fprintf(f, "%s%s", i ? " " : "", a); }
    fprintf(f, "\n");
    for (int k = 0; k < 7; k++) {
        const struct game *r = k < 3 ? T.gg[k] : T.ko[k - 3];
        fprintf(f, "games%d=", k);
        for (int i = 0; i < (k < 3 ? 6 : 4); i++) {
            char b[16];
            abbr_of(r[i].a, a, sizeof a); abbr_of(r[i].b, b, sizeof b);
            fprintf(f, "%s%s %s %d %d %d %d", i ? "," : "", a, b, r[i].ga, r[i].gb, r[i].ot, r[i].played);
        }
        fprintf(f, "\n");
    }
    fclose(f);
}

static int team_by_abbr(const char *a)
{
    for (int k = 0; k < OLYMPICS_NATIONS; k++) if (!strcmp(a, nation[k])) return team_of(k);
    return -1;
}

static int load(void)
{
    FILE *f = save_path[0] ? fopen(save_path, "r") : NULL;
    if (!f) return 0;
    char line[600];
    int ok = 1, got = 0;
    memset(&T, 0, sizeof T);
    while (fgets(line, sizeof line, f) && ok) {
        char *eq = strchr(line, '='), *p;
        if (line[0] == '#' || !eq) continue;
        *eq++ = 0;
        line[strcspn(line, "\r\n")] = 0;
        eq[strcspn(eq, "\r\n")] = 0;
        if (!strcmp(line, "phase")) { T.phase = atoi(eq); got |= 1; }
        else if (!strcmp(line, "round")) T.round = atoi(eq);
        else if (!strcmp(line, "me")) { ok = (T.me = team_by_abbr(eq)) >= 0; got |= 2; }
        else if (!strcmp(line, "groups") || !strcmp(line, "seeds")) {
            uint8_t *to = line[0] == 'g' ? T.grp : T.seed;
            int i = 0;
            for (p = strtok(eq, " "); p && i < 12; p = strtok(NULL, " "), i++) {
                int t = team_by_abbr(p);
                if (t < 0 && to == T.grp) ok = 0;
                to[i] = (uint8_t)(t < 0 ? 0 : t);
            }
            if (to == T.grp) { ok = ok && i == 12; got |= 4; }
        } else if (!strncmp(line, "games", 5)) {
            int k = atoi(line + 5), i = 0;
            if (k < 0 || k > 6) continue;
            struct game *r = k < 3 ? T.gg[k] : T.ko[k - 3];
            for (p = strtok(eq, ","); p && i < (k < 3 ? 6 : 4); p = strtok(NULL, ","), i++) {
                char a[8], b[8];
                int ga, gb, ot, pl;
                if (sscanf(p, "%7s %7s %d %d %d %d", a, b, &ga, &gb, &ot, &pl) != 6) continue;
                int ta = team_by_abbr(a), tb = team_by_abbr(b);
                if (ta < 0 || tb < 0) continue;
                r[i] = (struct game){ (uint8_t)ta, (uint8_t)tb, (uint8_t)ga, (uint8_t)gb, (uint8_t)ot, (uint8_t)pl };
            }
        }
    }
    fclose(f);
    if (!ok || got != 7 || T.phase <= NONE || T.phase >= DONE) { memset(&T, 0, sizeof T); return 0; }
    return 1;
}

void olympics_use(const char *file)
{
    snprintf(save_path, sizeof save_path, "%s", file ? file : "");
    if (chosen) olympics_apply();
}

/* ---- the setup menu's New Tournament ----------------------------------------------------------------------------------- */

static int row_index(void) { return rosters.playoff_rows ? rosters.playoff_rows - 1 : 0; }

void olympics_apply(void)
{
    kept = -1;
    setup_extra_mode = 0;
    memset(&T, 0, sizeof T);
    if (!chosen || !rosters.playoff_rows || !all_there()) return;
    setup_extra_mode = 1;                                 /* (New Tournament on the setup menu, after Shootout: New Playoffs stays the NHL's, Abdul 2026-11-29) */
    int r = row_index();
    memcpy(keep_row, roster_seats[r], 16);
    kept = r;
    for (int k = 0; k < OLYMPICS_NATIONS; k++) roster_seats[r][k] = (uint8_t)team_of(k);   /* (a row of the countries until a tournament is staged) */
    for (int k = OLYMPICS_NATIONS; k < 16; k++) roster_seats[r][k] = (uint8_t)team_of(k - OLYMPICS_NATIONS);
    if (load()) {                                         /* (a tournament kept: its game back in the tree) */
        uint16_t pl = g.postarts, gl = g.gamelevel, bo = g.bosgames, wb = g.WinBits, pt = g.potreeteam;
        stage();
        g.postarts = pl; g.gamelevel = gl; g.bosgames = bo; g.WinBits = wb; g.potreeteam = pt;   /* (the row alone: the tree is the save RAM's) */
    }
}

static int active(void) { return T.phase > NONE && kept >= 0 && g.postarts == (uint16_t)kept; }

static void new_playoffs(void)
{
    if (g.OptPlayMode != 5) return;                       /* (New Playoffs: the NHL's, as the cartridge's) */
    int me = nation_of(picked) >= 0 ? picked : team_of(0);
    if (me < 0 || kept < 0 || !all_there()) return;
    memset(&T, 0, sizeof T);
    T.me = me;
    int n[3] = { 0 };
    for (int k = 0; k < OLYMPICS_NATIONS; k++) T.grp[group_of[k] * 4 + n[group_of[k]]++] = (uint8_t)team_of(k);
    for (int rd = 0; rd < 3; rd++)
        for (int grp = 0; grp < 3; grp++)
            for (int k = 0; k < 2; k++) {
                struct game *x = &T.gg[rd][grp * 2 + k];
                x->a = T.grp[grp * 4 + sched[rd][k][0]];
                x->b = T.grp[grp * 4 + sched[rd][k][1]];
            }
    T.phase = GROUPS;
    advance();
    stage();
    MakeTree();
    save();
}

/* the player's game's result, the rest of the round decided, on to the player's next game */
static void settle(int home, int away, int ot)
{
    struct game *x = mine();
    if (x) {
        x->ga = (uint8_t)home;
        x->gb = (uint8_t)away;
        x->ot = (uint8_t)ot;
        x->played = 1;
    }
    struct game *r;
    int n = round_games(&r);
    for (int i = 0; i < n; i++) if (!r[i].played) decide(&r[i]);
    next_round();
    advance();
}

/* after a game of the tournament (EncodePW): its result, the player's next game into the tree */
static int resolve(void)
{
    if (!active()) return 0;
    settle(g.teams[0].tmscore, g.teams[1].tmscore, (g.sflags7 & 2) != 0);   /* (the home team's: the tree's row 4) */
    if (T.phase == DONE) g.gamelevel = 4;                 /* (the playoffs over: EncodePW clears the save RAM's tree) */
    else stage();
    save();
    return 1;
}

/* ---- the tournament's page --------------------------------------------------------------------------------------------- */

#define FLAGS 40
static struct { int up, page, n; struct { int x, y, team; } flag[FLAGS]; } P;   /* (the page as olympics_present draws over it) */
static SDL_SpinLock lock;

enum { C_HI = 3, C_LO = 1 };                                  /* (the playoff tree's colours: the player's team, the round's title) */

/* text at column x, row y of the page (rows 0 and 1: the window's, the rest the tree's plane, whose column 44 is the screen's left edge
 * as the page puts its scroll), palette attr, in the small font */
static void put(int x, int y, int attr, int font, const char *s)
{
    uint8_t b[96];
    int n = 2;
    b[n++] = 248; b[n++] = (uint8_t)attr; b[n++] = y < 2 ? 3 : 1; b[n++] = (uint8_t)(y < 2 ? x : x + 44); b[n++] = (uint8_t)y;   /* (code -8: attribute, map, x, y) */
    b[n++] = 249; b[n++] = (uint8_t)font;                                                          /* (code -7: the font) */
    for (; *s && n < (int)sizeof b - 2; s++) b[n++] = (uint8_t)*s;
    b[n++] = 0;
    if (n & 1) b[n++] = 0;
    b[0] = (uint8_t)(n >> 8); b[1] = (uint8_t)n;
    printsmallz(b, (unsigned)n);
}
static void putr(int right, int y, int attr, int font, int v)   /* (a number ending at column right) */
{
    char s[12];
    snprintf(s, sizeof s, "%d", v);
    put(right - (int)strlen(s) + 1, y, attr, font, s);
}
static void flag_at(int col, int y, int team)
{
    if (P.n < FLAGS) { P.flag[P.n].x = col * 8 + 2; P.flag[P.n].y = y * 8; P.flag[P.n].team = team; P.n++; }
}
static void title(const char *sub)
{
    put(11, 0, C_HI, 0, "Olympic Tournament");
    put(20 - (int)strlen(sub) / 2, 1, C_LO, 0, sub);
}

static void game_line(int col, int y, const struct game *x, int label)
{
    char a[8], b[8], s[24];
    abbr_of(x->a, a, sizeof a); abbr_of(x->b, b, sizeof b);
    int hi = x->a == T.me || x->b == T.me ? C_HI : C_LO;
    flag_at(col, y, x->a);
    put(col + 2, y, hi, 0, a);
    if (x->played) snprintf(s, sizeof s, "%d-%d", x->ga, x->gb);
    else snprintf(s, sizeof s, " v");
    put(col + 6, y, hi, 0, s);
    put(col + 10, y, hi, 0, b);
    flag_at(col + 13, y, x->b);
    if (x->played && x->ot) put(col + 16, y, C_LO, 0, "OT");
    (void)label;
}

static void page_groups(void)
{
    static const char *const gname[3] = { "Group A", "Group B", "Group C" };
    char sub[40];
    if (T.phase == GROUPS) snprintf(sub, sizeof sub, "Group stage, round %d of 3", T.round + 1);
    else snprintf(sub, sizeof sub, "Group stage: final tables");
    title(sub);
    for (int grp = 0; grp < 3; grp++) {
        int y = 4 + grp * 6;
        struct row r[4];
        table(grp, r);
        put(0, y, C_HI, 0, gname[grp]);
        static const struct { int x; const char *s; } head[8] = { { 16, "GP" }, { 19, "W" }, { 21, "OTW" }, { 25, "OTL" },
                                                                  { 29, "L" }, { 31, "GF" }, { 34, "GA" }, { 37, "PTS" } };
        for (int k = 0; k < 8; k++) put(head[k].x, y, C_HI, 0, head[k].s);
        for (int i = 0; i < 4; i++) {
            int yy = y + 1 + i, c = r[i].t == T.me ? C_HI : C_LO;
            char nm[24];
            name_of(r[i].t, nm, sizeof nm);
            nm[13] = 0;
            flag_at(0, yy, r[i].t);
            put(2, yy, c, 0, nm);
            putr(17, yy, c, 0, r[i].gp); putr(19, yy, c, 0, r[i].w); putr(23, yy, c, 0, r[i].otw); putr(27, yy, c, 0, r[i].otl);
            putr(29, yy, c, 0, r[i].l); putr(32, yy, c, 0, r[i].gf); putr(35, yy, c, 0, r[i].ga); putr(39, yy, c, 0, r[i].pts);
        }
    }
}

static void page_knockout(void)
{
    static const char *const rname[] = { "Qualification", "Quarterfinals", "Semifinals" };
    const char *sub = T.phase == QUAL ? "Qualification" : T.phase == QUARTERS ? "Quarterfinals" : T.phase == SEMIS ? "Semifinals"
                    : T.phase == MEDALS ? "Bronze and gold medal games" : "Final results";
    title(sub);
    int y = 4;
    int last = T.phase == DONE ? 3 : T.phase - QUAL;
    for (int k = 0; k <= last && k < 4; k++) {
        int n = k == 2 || k == 3 ? 2 : 4;
        if (k == 3) { put(2, y, C_HI, 0, "Bronze medal"); put(21, y, C_HI, 0, "Gold medal"); }
        else put(1, y, C_HI, 0, rname[k]);
        y++;
        for (int i = 0; i < n; i++) game_line(i & 1 ? 21 : 2, y + i / 2, &T.ko[k][i], k);
        y += (n + 1) / 2 + 1;
    }
    if (T.phase == DONE) {
        const struct game *b = &T.ko[3][0], *gld = &T.ko[3][1];
        int med[3] = { winner(gld), loser(gld), winner(b) };
        static const char *const mname[3] = { "Gold", "Silver", "Bronze" };
        for (int i = 0; i < 3; i++) {
            char nm[24];
            name_of(med[i], nm, sizeof nm);
            put(4, y + i, C_HI, 0, mname[i]);
            flag_at(11, y + i, med[i]);
            put(14, y + i, med[i] == T.me ? C_HI : C_LO, 0, nm);
        }
    }
}

static void footer(void)
{
    char s[60], a[24], b[24];
    const struct game *x = mine();
    if (x) {
        name_of(x->b, a, sizeof a); name_of(x->a, b, sizeof b);
        snprintf(s, sizeof s, "Next: %s at %s", a, b);
    } else if (T.phase == DONE) {
        const struct game *gld = &T.ko[3][1], *br = &T.ko[3][0];
        snprintf(s, sizeof s, "%s", winner(gld) == T.me ? "You won gold!" : loser(gld) == T.me ? "You won silver"
                                   : winner(br) == T.me ? "You won bronze" : "Your tournament is over");
    } else snprintf(s, sizeof s, " ");
    put(20 - (int)strlen(s) / 2, 23, C_HI, 0, s);
    if (T.phase != GROUPS) put(9, 26, C_LO, 0, "Left/Right: groups/games");
}

static void draw_page(void)
{
    SDL_AtomicLock(&lock);
    P.n = 0;
    SDL_AtomicUnlock(&lock);
    uint16_t saved = g.disflags;
    g.disflags |= HI(dfng);
    Vmaddr(g.VSCRLPM);                                    /* (the tree's plane unscrolled: its column 44 at the left edge) */
    vdp_data(0xFEA0);
    Vmaddr(g.VSPRITES);                                   /* (no sprites: the Stanley Cup's is the NHL's) */
    vdp_data32(0);
    g.disflags = saved;
    g.DispAttribCtr = 0;
    g.Sattsize = 0;
    put(0, 0, 0, 0, "");
    eraser(0x28, 2, 0x7FF);
    put(-44, 2, 0, 0, "");
    eraser(0x80, 0x1A, 0x7FF);
    if (P.page == 0) page_groups(); else page_knockout();
    footer();
}

static int screen(void)
{
    if (!active() && !(T.phase == DONE && kept >= 0 && g.postarts == (uint16_t)kept)) return 0;
    P.page = T.phase == GROUPS ? 0 : 1;
    draw_page();
    g.palcount = 0x18;
    song(SYM_SngEOG);
    P.up = 1;
    const char *test = getenv("OLYMPICS_TEST");            /* (a test's: each page shown 40 frames; "sim": the player's games decided too, each page in turn) */
    int frames = 0, armed = 0;                            /* (armed: every button let go since the page came up) */
    for (;;) {
        waitxc1();
        if (test && ++frames == 40) {
            if (!strstr(test, "sim") || T.phase == DONE || !mine()) break;
            int h = (int)randomd0(5), a = (int)randomd0(5);
            settle(h == a ? h + 1 : h, a, h == a);
            if (T.phase == DONE) { g.gamelevel = 4; }
            P.page = T.phase == GROUPS ? 0 : 1;
            frames = 0;
            P.up = 0;
            draw_page();
            P.up = 1;
            continue;
        }
        uint16_t d0, d1, d2, held, e1, held2;
        ReadJoy1(&d0, &d1, &d2, &held);
        ReadJoy2(&d0, &e1, &d2, &held2);
        held |= held2;
        d1 |= e1;                                         /* (new presses only, and none until every button held into the page is let go: */
        if (!armed) { armed = !held; continue; }          /*  a held Left / Right turned the page every frame and a held Start went on through */
        if (d1 & 0x80) break;                             /*  the next screens: "there needs to be some input debounce when switch screens */
        if ((d1 & 0xC) && T.phase != GROUPS) {            /*  between groups/games", Abdul 2026-11-30) */
            P.page ^= 1;
            P.up = 0;
            draw_page();
            P.up = 1;
        }
    }
    P.up = 0;
    if (T.phase == DONE) {                                /* (the tournament over: New Tournament on the menu again) */
        memset(&T, 0, sizeof T);
        save();
        if (save_path[0]) remove(save_path);
        g.OptPlayMode = g.TempOptPlayMode = 5;
    }
    return 1;
}

/* ---- the flags and the medal in full colour ---------------------------------------------------------------------------- */

static uint32_t blend(uint32_t d, uint32_t s, int a)    /* (a 0-256) */
{
    uint32_t r = (((s >> 16) & 255) * (unsigned)a + ((d >> 16) & 255) * (unsigned)(256 - a)) >> 8;
    uint32_t gg = (((s >> 8) & 255) * (unsigned)a + ((d >> 8) & 255) * (unsigned)(256 - a)) >> 8;
    uint32_t b = ((s & 255) * (unsigned)a + (d & 255) * (unsigned)(256 - a)) >> 8;
    return 0xFF000000u | r << 16 | gg << 8 | b;
}

/* team's flag (its logo's opaque part) area-averaged to fw x fh at x, y */
static void draw_flag(uint32_t *pic, int w, int h, int pitch, int x, int y, int team, int fw, int fh)
{
    static uint32_t logo[ART_LOGO * ART_LOGO];
    const struct rosters_full *F = rosters_full_colour(team, NULL);
    if (F && F->has_logo) memcpy(logo, F->logo, sizeof logo);
    else {                                                /* (no full-colour logo: the game's own, its colour 0 clear) */
        struct romsrc rs;
        uint8_t px[ART_LOGO * ART_LOGO];
        uint16_t pal[16];
        romsrc_game(&rs);
        const struct RosterTeam *R = rosters_team((uint16_t)team);
        if (art_logo_at(&rs, R->logo, px) < 0) return;
        memcpy(pal, R->logo_colours, sizeof pal);
        for (int i = 0; i < ART_LOGO * ART_LOGO; i++) logo[i] = px[i] ? 0xFF000000u | art_rgb(pal[px[i] & 15]) : 0;
    }
    int x0 = ART_LOGO, y0 = ART_LOGO, x1 = -1, y1 = -1;
    for (int j = 0; j < ART_LOGO; j++)
        for (int i = 0; i < ART_LOGO; i++)
            if ((logo[j * ART_LOGO + i] >> 24) > 128) { if (i < x0) x0 = i; if (i > x1) x1 = i; if (j < y0) y0 = j; if (j > y1) y1 = j; }
    if (x1 < x0) return;
    int sw = x1 - x0 + 1, sh = y1 - y0 + 1;
    for (int j = 0; j < fh; j++)
        for (int i = 0; i < fw; i++) {
            int px = x + i, py = y + j;
            if (px < 0 || py < 0 || px >= w || py >= h) continue;
            int ax = x0 + i * sw / fw, bx = x0 + (i + 1) * sw / fw, ay = y0 + j * sh / fh, by = y0 + (j + 1) * sh / fh;
            if (bx <= ax) bx = ax + 1;
            if (by <= ay) by = ay + 1;
            unsigned r = 0, gg = 0, b = 0, n = 0;
            for (int v = ay; v < by; v++)
                for (int u = ax; u < bx; u++) {
                    uint32_t c = logo[v * ART_LOGO + u];
                    r += (c >> 16) & 255; gg += (c >> 8) & 255; b += c & 255; n++;
                }
            pic[py * pitch + px] = 0xFF000000u | (r / n) << 16 | (gg / n) << 8 | (b / n);
        }
}

/* a gold medal on its ribbon, centred on cx, cy (anti-aliased) */
static void draw_medal(uint32_t *pic, int w, int h, int pitch, int cx, int cy, int rad)
{
    for (int y = cy - rad * 2 - 2; y <= cy + rad + 1; y++)
        for (int x = cx - rad - 1; x <= cx + rad + 1; x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            uint32_t *p = &pic[y * pitch + x];
            int dy = y - (cy - rad);                     /* (the ribbon: a V from above the medal) */
            if (y < cy - rad + 3 && dy > -rad - 2) {
                int off = abs(x - cx), band = rad / 2 + (cy - rad - y) / 3;
                if (off >= band - 3 && off <= band + 1) *p = blend(*p, off <= band - 1 ? 0xFF1E3C96u : 0xFFC8102Eu, 256);
            }
            float d = SDL_sqrtf((float)((x - cx) * (x - cx) + (y - cy) * (y - cy)));
            float a = (float)rad + 0.5f - d;
            if (a <= 0) continue;
            if (a > 1) a = 1;
            float t = (float)((x - cx) - (y - cy)) / (float)(2 * rad);   /* (light from the top left) */
            int sh = (int)(200 - t * 70);
            if (d > rad - 2.5f) sh -= 50;                /* (its rim) */
            if (d < rad * 0.55f && d > rad * 0.55f - 1.5f) sh -= 40;   /* (the inner ring) */
            if (sh < 60) sh = 60;
            if (sh > 255) sh = 255;
            uint32_t gold = 0xFF000000u | (uint32_t)(sh) << 16 | (uint32_t)(sh * 180 / 255) << 8 | (uint32_t)(sh * 40 / 255);
            *p = blend(*p, gold, (int)(a * 256));
        }
}

void olympics_present(uint32_t *pic, int w, int h, int pitch)
{
    if (!P.up) return;
    int ox = (w - 320) / 2;
    SDL_AtomicLock(&lock);
    for (int i = 0; i < P.n; i++) draw_flag(pic, w, h, pitch, ox + P.flag[i].x, P.flag[i].y, P.flag[i].team, 12, 8);
    SDL_AtomicUnlock(&lock);
    draw_medal(pic, w, h, pitch, ox + 300, 20, 9);
}

/* ---- the Game page's row ----------------------------------------------------------------------------------------------- */

/* the setup menu's sixth play mode (src/optsetup.c setup_extra_*): its name, and Team 1 stepping through the countries */
static struct Text mode_text(void)
{
    static const uint8_t word[] = { 0, 16, 'N', 'e', 'w', ' ', 'T', 'o', 'u', 'r', 'n', 'a', 'm', 'e', 'n', 't', 0, 0 };   /* (a String: its length word, the letters, a 0) */
    return (struct Text){ word, 0 };
}
static struct Text stats_title(void)                     /* (Playoff Stats: the tournament's, as wide, at the same place) */
{
    static const uint8_t word[] = { 0, 22, 0xBD, 7, 4, 'O', 'l', 'y', 'm', 'p', 'i', 'c', ' ', ' ', 'S', 't', 'a', 't', 's', 0xBD, 14, 1 };
    return (struct Text){ active() ? word : NULL, 0 };
}
static const uint8_t *menu_item(uint32_t item)          /* (the menus' Playoff Stats: the tournament's, as wide) */
{
    static const uint8_t from[] = "  Playoff Stats   ";
    static const uint8_t word[] = { 0, 20, ' ', ' ', 'O', 'l', 'y', 'm', 'p', 'i', 'c', ' ', 'S', 't', 'a', 't', 's', ' ', ' ', ' ' };
    if (!active() || m16(item) != 20 || memcmp(rom_ptr(item + 2), from, sizeof from - 1)) return NULL;
    return word;
}
static struct Text continue_text(void)
{
    static const uint8_t word[] = { 0, 22, 'C', 'o', 'n', 't', 'i', 'n', 'u', 'e', ' ', 'T', 'o', 'u', 'r', 'n', 'a', 'm', 'e', 'n', 't', 0 };
    return (struct Text){ active() ? word : NULL, 0 };
}
static uint16_t mode_team(uint16_t team, int16_t d2)
{
    int k = nation_of(team);
    if (k < 0) { k = 0; d2 = 0; }                         /* (not a country: Canada) */
    for (int n = 0; n < OLYMPICS_NATIONS; n++) {          /* (the next the roster set has) */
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
    playoff_resolve_hook = resolve;
    playoff_screen_hook = screen;
    setup_extra_mode_text = mode_text;
    setup_extra_team = mode_team;
    setup_continue_text = continue_text;
    playoff_stats_title = stats_title;
    menu_item_text_hook = menu_item;
    olympics_apply();
}

const char *olympics_nation(int k) { return k >= 0 && k < OLYMPICS_NATIONS ? nation[k] : ""; }
