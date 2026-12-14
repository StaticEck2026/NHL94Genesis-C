/* Season mode (src/rules.h RULE_SEASON): the places the cartridge's code calls the season, NHL94Genesis src's IF SEASON=1
 * blocks outside src/season, each as the season ROM has it. The season's routines run in the season code's machine
 * (mods/season/season_rt.c season_enter) with the registers the 68000 routine takes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "rules.h"
#include "season_gen.h"
#include "season_equ_gen.h"
#include "season32_gen.h"
#include "season.h"
#include "difficulty.h"

static uint8_t rb(uint32_t a) { return r8(ram_at(a), 0); }
static void wb(uint32_t a, uint8_t v) { w8(ram_at(a), 0, v); }
static int bit(uint32_t a, int n) { return (rb(a) >> n) & 1; }
static void bset(uint32_t a, int n) { wb(a, (uint8_t)(rb(a) | 1 << n)); }
static void bclr(uint32_t a, int n) { wb(a, (uint8_t)(rb(a) & ~(1 << n))); }
static uint32_t team_addr(const struct Team *tm) { return rp_addr(team_place(tm)); }
static void run(uint32_t addr) { season_enter(addr, NULL, NULL); }

/* sram94.asm ClearSRAM (SEASON=1): the default rosters, lines and no created players in the cleared copy */
/* an extension's places in the season's code (tools/season/season_xlat.py EXT_AT) */
void (*season_ext_hook)(uint32_t routine, int at_return);
void season_ext_at(uint32_t routine, int at_return)
{
    if (DF_ON() && !at_return) df_season_at(routine);   /* (the difficulty mod's season parts: a new season's step, the standings' line) */
    if (season_ext_hook) season_ext_hook(routine, at_return);
}
/* a season mode chosen on the setup menu (native/ext.h ext_season_open): the mode to go on with, or -1 back to the menu */
int (*season_open_hook)(int mode);
/* a human season game's result about to go into save RAM (phase 0, SeasonGameOver next) and in it (phase 1) (native/ext.h
 * ext_season_over) */
void (*season_over_hook)(int phase);

/* save RAM changed under the game (an extension put another season in it, ext_season_open): work RAM's copy read again
 * and checked, as at power on (sram94.asm InitSaveRAM) */
void season_save_reread(void)
{
    ReadSRAM(0, season_save_bytes() > 0x8000u ? 0x8000u : season_save_bytes(), RAM_BASE);
    ValidateSRAM();
}

void season_clear_save(void)
{
    run(SX_DefaultRosters);
    run(SX_DefaultLineData);
    run(SX_ClearCreatedPlayers);
}
/* sram94.asm MakeSRAMChecksum: GameFlags bit 7, a batch of writes whose checksum comes at its end */
int season_batch_sum(void) { return bit(SQ_GameFlags, 7); }

/* optsetup94.asm GameSetUp: jmp (GameSetUpSeason).l */
void season_game_setup(void) { run(SX_GameSetUpSeason); }

/* hockey94.asm Begin: the RAM cleared through the season's state ($E11C), the frame map the cartridge's */
uint32_t season_begin_clear_end(void) { return 0xE11C; }
void season_begin(void) { s_w32(SQ_framermapptr, 0); }

/* hockey94.asm restoreteams: each team's season injuries (a2 the team; .r runs for both teams) */
void season_restore_team(struct Team *tm)
{
    season_cpu in = S;
    in.a[2] = team_addr(tm);
    season_enter(SX_SetSeasonInjuries, &in, NULL);
}
/* hockey94.asm CheckInjury: jmp (SeasonShowInjury).l */
void season_check_injury(void) { run(SX_SeasonShowInjury); }
/* hockey94.asm clockcont_0 .sc: a season's Stanley Cup: the champion noted */
void season_cup_won(void)
{
    if (!bit(SQ_GameFlags, 3)) return;
    bset(SQ_sflags13, 2);
    uint16_t home = g.teams[0].tmteam, away = g.teams[1].tmteam;
    s_w16(SQ_cupwinner, home);
    if (!((int16_t)g.teams[0].tmscore > (int16_t)g.teams[1].tmscore)) s_w16(SQ_cupwinner, away);
}
/* print94.asm Framer: jsr (SeasonFramerMap).l -> a1, the frame's map: the one a season screen stored (0: none,
 * FramerMap as the cartridge). framermapptr sits in RAM the game reuses (the replay), so in a game it holds junk:
 * SeasonFramerMap takes only CreateFramerMap from it; anything else is the cartridge's own FramerMap (0). */
uint32_t season_framer_map(void)
{
    uint32_t stored = s_r32(SQ_framermapptr);
    if (!stored) return 0;
    season_cpu out;
    season_enter(SX_SeasonFramerMap, &S, &out);
    return out.a[1] == stored ? stored : 0;
}
/* scout94.asm / cards94.asm: SeasonAttribAdjust in place of AttribAdjust (d0 the rating, d1 the player, d7 the club) */
uint16_t season_attrib_adjust(uint16_t d0, uint16_t player, uint16_t team)
{
    season_cpu in = S, out;
    in.d[0] = (in.d[0] & 0xFFFF0000u) | d0;
    in.d[1] = (in.d[1] & 0xFFFF0000u) | player;
    in.d[7] = (in.d[7] & 0xFFFF0000u) | team;
    season_enter(SX_SeasonAttribAdjust, &in, &out);
    return (uint16_t)out.d[0];
}

/* optsetup94.asm SetupStart (SEASON=1): the season's play modes. 1: done here (a season screen ran, or the menu
 * again); 0: on to MakeTree, as the cartridge (Regular Season ... Shootout use the team data, Game With Trades the
 * saved rosters) */
int season_setup_start(void)
{
    uint16_t d0 = g.TempOptPlayMode;
    bclr(SQ_GameFlags, 3); bclr(SQ_GameFlags, 4); bclr(SQ_GameFlags, 5);
    bclr(SQ_sflags10, 2); bclr(SQ_sflags10, 4); bclr(SQ_sflags10, 5); bclr(SQ_sflags10, 6);
    bclr(SQ_sflags11, 6);
    if (season_open_hook && d0 >= 5 && d0 <= 11) {         /* (an extension's own place first: its list of seasons) */
        int m = season_open_hook(d0);
        if (m < 0) { season_reset(); restart_at(Opening2); return 1; }   /* (back to the setup menu) */
        if (m >= 5 && m <= 11) d0 = (uint16_t)m;
    }
    if (d0 == 5) { g.OptPlayMode = 0; return 0; }        /* .gtrades: clr.w (OptPlayMode).w, jmp MakeTree */
    if (d0 < 5) { bset(SQ_sflags11, 6); return 0; }       /* .teamdata */
    switch (d0) {
    case 6: bset(SQ_GameFlags, 3); bset(SQ_GameFlags, 4); break;   /* New Season */
    case 7: bset(SQ_GameFlags, 3); break;                 /* Continue Season */
    case 8: bset(SQ_sflags10, 2); run(SX_TradePlayers); return 1;
    case 9:
        if ((int16_t)s_r16(SQ_createdcount) >= 0x14) break;
        bset(SQ_sflags10, 4); run(SX_CreatePlayer); return 1;
    case 10: bset(SQ_sflags10, 5); run(SX_SignFreeAgents); return 1;
    case 11: bset(SQ_sflags10, 6); run(SX_ReleasePlayers); return 1;
    default: break;
    }
    season_reset();
    restart_at(Opening2);                                 /* .backmenu: jmp Opening2 */
    return 1;
}

/* optsetup94.asm ChangeOption .set (SEASON=1), after the play mode is stored: Create Player with 20 created goes on to
 * Sign Free Agents; Continue Season with no season saved steps on past it. 1: done (rtsSetup) */
int season_mode_set(uint16_t line, int16_t d2)
{
    if (line != 0) return 0;
    if (g.OptPlayMode == 9 && (uint16_t)s_r16(SQ_createdcount) >= 0x14) g.OptPlayMode = 10;
    if (g.OptPlayMode != 7) return 0;
    if (rb(SQ_SeasonLength) != 0) return 0;
    if (rb(RAM_BASE + SQL(SRSeasonHeader) + 1) != 0) return 0;
    if (d2 < 0) g.OptPlayMode--;
    else g.OptPlayMode++;
    return 1;
}

/* optsetup94.asm PlayModeValues (SEASON=1): the names of mode 0 (Regular Game) and modes 5-11, as print's String */
struct Text season_mode_text(uint16_t mode)
{
    static const char *const names[7] = { "Game With Trades    ", "New Season          ", "Continue Season     ", "Trade Players       ",
                                          "Create Player       ", "Sign Free Agents    ", "Release Players     " };
    static uint8_t s[8][22];
    unsigned k = mode == 0 ? 7 : (unsigned)(mode - 5) % 7;   /* (mode 0: the season ROM calls one game "Regular Game") */
    s[k][0] = 0; s[k][1] = 22;
    memcpy(s[k] + 2, k == 7 ? "Regular Game        " : names[k], 20);
    return (struct Text){ s[k], 0 };
}

/* setup94.asm Opening2: the season first (clr.l framermapptr, jsr SeasonMain), then after GameSetUp SetContTeams */
void season_opening2(void)
{
    season_rosters_put_back();
    season_reset();
    s_w32(SQ_framermapptr, 0);
    run(SX_SeasonMain);
}
/* With the program's select-sides screen at the start of a game (setup_no_players: the options have no Players line), the
 * pads' teams come from it (native_apply_seats), so the cartridge's Controller Setup is not shown as well (Abdul
 * 2026-12-06: two controller screens one after the other). SetContTeams' own start values then: pad 1 home, the rest
 * none, a demo none */
void season_set_cont_teams(void)
{
    extern uint8_t setup_no_players;
    if (!setup_no_players && !getenv("NHL94_TEST_NOPLAYERS")) { run(SX_SetContTeams); return; }   /* (test aid: as with select sides at the start) */
    run(SX_ControllerSetupScreen);                      /* (its VRAM, fonts and planes, never shown: the screen stays black and the
                                                         * scouting report counts on that VRAM; without it it drew over Games
                                                         * Today's planes, Abdul 2026-12-06) */
    g.disflags &= (uint16_t)~HI(2);                     /* (SetContTeams' bclr #2,disflags: the display on, the palette still black) */
    g.cont1team = (int16_t)g.demoflag < 0 ? 1 : 0;
    g.cont2team = g.cont3team = g.cont4team = 0;
}

/* setup94.asm GameOver: a season game: the Cup screen when it was won, the season's result, then the title. 1: done */
int season_game_over(void)
{
    if (!bit(SQ_GameFlags, 3)) return 0;
    if (bit(SQ_sflags13, 2)) run(SX_StanleyCupScreen);
    if (season_over_hook) season_over_hook(0);
    run(SX_SeasonGameOver);
    if (season_over_hook) season_over_hook(1);
    ExitToOpening();
    return 1;
}

/* collide94.asm setInjuryType: bclr #1,sflags12 first; out for the game: SeasonMultiGameInjury (a0 the team, d1 its
 * tmpdst offset) */
void season_injury_begin(void) { bclr(SQ_sflags12, 1); }
/* collide94.asm setInjuryType: jsr (SeasonFgtbyte).l: after a multi-game injury this game (sflags13 bit 1) NHL 95 skips the
 * checker's fighting byte and goes on with d0 still FallDown's random number (0 standing as 1) */
uint16_t season_fgtbyte(struct SortObj *checker, struct SortObj *hurt, uint16_t d0)
{
    if (!bit(SQ_sflags13, 1)) return getFgtbyte(checker, hurt);
    return d0 ? d0 : 1;
}
void season_multi_injury(struct Team *tm, uint16_t slot)
{
    season_cpu in = S;
    in.a[0] = team_addr(tm);
    in.d[1] = (in.d[1] & 0xFFFF0000u) | (uint16_t)(slot * 2);
    season_enter(SX_SeasonMultiGameInjury, &in, NULL);
}

/* the saved rosters are in play: a season game or Game With Trades (sflags11 bit 6 clear) */
int season_saved_rosters(void) { return RULE(RULE_SEASON) && !bit(SQ_sflags11, 6); }

/* a season game is on (GameFlags bit 3): its Setup cleared OptNOP, the pads' teams came from SetContTeams */
int season_game(void) { return RULE(RULE_SEASON) && bit(SQ_GameFlags, 3); }

/* scout94.asm ScoutingReport: a season game keeps its hot / cold tables (built by the season), only the lists again */
/* hockey94.asm ResetClock (LEAGUE=32 SeasonOTClock): a season's regular season overtime in a league that has overtime
 * losses is 5:00; the shootout after it (SeasonOvertimeResult sets GameFlags bit 2) has 3 rounds before sudden death */
uint16_t season_ot_clock(uint16_t d0)
{
    return bit(SQ_GameFlags, 3) && !bit(SQ_SeasonFlags, 5) && season_overtime() ? 5 * 60 : d0;
}
/* hockey94.asm clockcont_0 .eop (SeasonPlayoffOT): a season playoff game's overtime goes on until a goal, as in 95 (its
 * human games run as OptPlayMode 0, which ends a tied game after one overtime) */
int season_playoff_ot(void) { return bit(SQ_GameFlags, 3) && bit(SQ_SeasonFlags, 5); }
int season_shoot_rounds(void) { return bit(SQ_GameFlags, 3) && bit(SQ_GameFlags, 2) ? 3 : 5; }
int season_keep_hotcold(void) { return RULE(RULE_SEASON) && bit(SQ_GameFlags, 3) && !bit(SQ_sflags11, 6); }

/* stats94.asm AttribAdjust's place on the pause / stats screens: SeasonAttribRatingHook, 0 when player d0 of team a2
 * is out (no adjustment) */
int season_attrib_rating(uint16_t player, struct Team *tm)
{
    if (!bit(SQ_GameFlags, 3) || bit(SQ_sflags11, 6)) return 1;
    season_cpu in = S, out;
    in.d[0] = (in.d[0] & 0xFFFF0000u) | player;
    in.d[7] = (in.d[7] & 0xFFFF0000u) | tm->tmteam;
    season_enter(SX_SeasonPlayerOut, &in, &out);
    return !out.z;                                          /* (Z: out) */
}

/* crowd94.asm SortHotColdStarters: SeasonStarterListPtr, the starters of a season game's saved lines (the first set of
 * the team's SRLines record, read from save RAM into starterbuf), else the team data's (NULL). One copy a team struct,
 * so the home and away lists can be held at once */
const uint8_t *season_starters(struct Team *tm)
{
    static uint8_t buf[2][8];
    if (!bit(SQ_GameFlags, 3) || bit(SQ_sflags11, 6)) return NULL;
    season_cpu in = S, out;
    in.a[0] = team_addr(tm);
    season_enter(SX_SeasonStarterListPtr, &in, &out);
    if (out.a[0] != SQ_starterbuf) return NULL;             /* (save RAM not valid: the team data's) */
    uint8_t *b = buf[tm == &g.teams[1] ? 1 : 0];
    for (int i = 0; i < 8; i++) b[i] = s_r8(SQ_starterbuf + (uint32_t)i);
    return b;
}

/* setup94.asm InitTeamStructure: the line sets of a team with its saved roster (LoadTeamLines, a2 the team) */
int season_team_lines(struct Team *tm)
{
    if (!season_saved_rosters()) return 0;
    season_cpu in = S;
    in.a[2] = team_addr(tm);
    season_enter(SX_LoadTeamLines, &in, NULL);
    return 1;
}

/* The saved rosters in the port's roster tables (src/rosters.h): the season ROM reads a team's players through
 * GetRosterName / GetJerseyNumber and its counts through the Count hooks (stats94.asm, setup94.asm IF SEASON=1); the
 * port reads them all from roster_team, so a team that plays with its saved roster gets that roster there (its
 * names, numbers, ratings and counts from the season's routines) while the game is on, and the cartridge's again
 * after (season_rosters_put_back). */
static struct RosterTeam kept[ROSTERS_MAX];
static uint8_t kept_has[ROSTERS_MAX];

void season_rosters_put_back(void)
{
    for (int t = 0; t < ROSTERS_MAX; t++)
        if (kept_has[t]) { roster_team[t] = kept[t]; kept_has[t] = 0; }
}

static uint16_t count(uint32_t addr, uint16_t team)
{
    season_cpu in = S, out;
    in.d[7] = (in.d[7] & 0xFFFF0000u) | team;
    season_enter(addr, &in, &out);
    return (uint16_t)out.d[0];
}

/* FreeAgentTeam: the first team number past the league's saved rosters (LeagueTeams: 28 with the cartridge's
 * teams, 34 in a 32-team league, its all-star teams included) */
static uint16_t season_fa_team(void) { return season_league == 32 ? 34 : 0x1C; }

/* cards94.asm DrawPlayerPicture (SEASON=1): SeasonPictureRef. With saved rosters, player *player of team *team is the
 * saved roster's player: both become his team and slot in the team data, whose roster (the one kept before a
 * season game's override) the picture lists are read from. NULL: a created player (no photo, NoPicSkater1). */
const struct RosterTeam *season_picture_ref(uint16_t *player, uint16_t *team)
{
    if (bit(SQ_sflags11, 6) || *team >= season_fa_team()) return rosters_team(*team);
    season_cpu in = S, out;
    in.d[0] = (in.d[0] & 0xFFFF0000u) | *player;
    in.d[1] = (in.d[1] & 0xFFFF0000u) | *team;
    season_enter(SX_SeasonPictureRef, &in, &out);
    if (out.z) return NULL;
    *player = (uint16_t)out.d[0];
    *team = (uint16_t)out.d[1];
    if (*team >= ROSTERS_MAX) return NULL;
    return kept_has[*team] ? &kept[*team] : rosters_team(*team);
}

void season_roster_team(uint16_t team)
{
    if (!RULE(RULE_SEASON)) return;
    if (!season_saved_rosters()) { season_rosters_put_back(); return; }
    if (team >= ROSTERS_MAX || team >= season_fa_team()) return;
    if (!kept_has[team]) { kept[team] = roster_team[team]; kept_has[team] = 1; }
    struct RosterTeam *T = &roster_team[team];
    *T = kept[team];
    uint16_t n = count(SX_GetPlayerCountD7, team), gl = count(SX_GetGoalieCountD7, team), fw = count(SX_GetForwardCountD7, team);
    if (n > RS_ROSTER) n = RS_ROSTER;
    T->players = (uint8_t)n;
    T->goalies = (uint8_t)gl;
    T->forwards = (uint8_t)fw;
    T->defensemen = (uint8_t)(n - gl - fw);
    for (uint16_t k = 0; k < n; k++) {
        season_cpu in = S, out;
        in.d[0] = (in.d[0] & 0xFFFF0000u) | k;
        in.d[7] = (in.d[7] & 0xFFFF0000u) | team;
        season_enter(SX_GetRosterName, &in, &out);
        uint32_t a1 = out.a[1];
        struct RosterPlayer *P = &T->player[k];
        memset(&P->name, 0, sizeof P->name);
        uint16_t len = s_r16(a1);
        if (len < 2) len = 2;
        if (len > RS_TEXT - 1) len = RS_TEXT - 1;
        P->name.at = a1;
        for (uint16_t i = 0; i < len; i++) P->name.s[i] = s_r8(a1 + i);
        P->name.s[0] = (uint8_t)(len >> 8); P->name.s[1] = (uint8_t)len;
        uint32_t rec = a1 + s_r16(a1);
        for (int i = 0; i < 7; i++) {
            uint8_t b = s_r8(rec + 1 + (uint32_t)i);
            P->rating[2 * i] = b >> 4;
            P->rating[2 * i + 1] = b & 15;
        }
        in = S;
        in.d[0] = (in.d[0] & 0xFFFF0000u) | k;
        in.d[7] = (in.d[7] & 0xFFFF0000u) | team;
        season_enter(SX_GetJerseyNumber, &in, NULL);
        P->number = s_r8(SQ_jerseynum);
    }
    if (getenv("NHL94_TEST_SEASONROSTERS")) {           /* (test aid: the saved roster against the cartridge's, players that differ) */
        const struct RosterTeam *C = &kept[team];
        fprintf(stderr, "season roster %u: %u players (%u G %u F %u D), cartridge %u (%u G %u F %u D)\n", team, T->players, T->goalies,
                T->forwards, T->defensemen, C->players, C->goalies, C->forwards, C->defensemen);
        for (unsigned k = 0; k < T->players && k < RS_ROSTER; k++)
            if (memcmp(T->player[k].name.s, C->player[k].name.s, RS_TEXT) || T->player[k].number != C->player[k].number
                || memcmp(T->player[k].rating, C->player[k].rating, LR_RATINGS))
                fprintf(stderr, "  slot %u: %.*s #%02X / cartridge %.*s #%02X\n", k, (int)(T->player[k].name.s[1] - 2), T->player[k].name.s + 2,
                        T->player[k].number, (int)(C->player[k].name.s[1] - 2), C->player[k].name.s + 2, C->player[k].number);
    }
}
