/* optsetup94.asm: the game setup screen. The option menu (up / down move the frame over the nine
 * lines, six shown at a time; left / right change an option within its limits), the team blocks
 * with their logos and the player cards between them, then the game (Start) or, after six
 * minutes without a press, the demo.
 *
 * Options (d7 = line * 2, the offset from OptPlayMode): 0 OptPlayMode (Regular Season, Continue
 * Playoffs, New Playoffs, New Playoffs/7 game, Shootout), 2 OptNOP, 4 Opt1team, 6 Opt2team,
 * 8 Optperlen, $A OptGoalie, $C OptUserRec (0 On), $E OptPen (0 Off), $10 OptLine (0 On, 2 Auto).
 * setupcardflags (high byte) bits: 0 a player card up, 1 the card's side (visitors), 2 / 3 the
 * home / visitors block drawn, 5 C pressed, 6 / 7 the home / visitors logo shown. */
#include <string.h>
#include "game.h"
#include "rules.h"
#include "hal.h"
#include "rom.h"
#include "symbols_gen.h"
#include "optsetup_strings_gen.h"

#define CARD(n) HI(n)                                    /* setupcardflags bits (btst on the word's high byte) */
static uint16_t option(uint16_t line) { return g.options[line / 2]; }   /* (line: the option's byte offset) */

/* The host's: 1 leaves the Players line out of the menu (the select-sides screen says who plays). 0 is the cartridge's menu, which every check plays. */
uint8_t setup_no_players;
/* The host's (game.h: the window's, always; 0 headless and in a session): 1 leaves out of the menu the lines the play mode does not use, as NHL 95 Genesis
 * does (setup95.asm FixModeOptions / PrintOptionName: New Season, Continue Season, Create Player, Sign Free Agents and Release
 * Players show Play Mode alone, Trade Players the two teams too), and here too the lines the cartridge's cursor passes over in a
 * mode (a shootout's Per. Length, User Records, Penalties and Line Changes; continued playoffs' Players; a demo's Goalies and User
 * Records; User Records without the battery). 0 is the cartridge's menu. */
uint8_t setup_mode_lines;
uint8_t setup_extra_mode;                                  /* (the host's sixth play mode: game.h) */
struct Text (*setup_extra_mode_text)(void);
int (*perlen_extra_hook)(void);
uint16_t (*setup_extra_team)(uint16_t team, int16_t d2);
struct Text (*setup_continue_text)(void);
uint8_t setup_rosters_want, setup_rosters_line, setup_fast;
uint8_t setup_rows;                                       /* (game.h: 0 the cartridge's 6) */
static int rows(void) { return setup_rows >= 6 && setup_rows <= 8 ? setup_rows : 6; }
uint16_t setup_line;
struct Text (*setup_rosters_text)(void);
void (*setup_rosters_hook)(int16_t d2);
/* The Fighting line ($12: mods/fight/fight.c), there while fighting is on (the Game page's Fighting row), taken at the screen's start: On
 * or Off for the game (FightOpt, the words the NHL94Genesis fight mod and its season keep: game.h). In the menu it sits under
 * Penalties, before Line Changes (Abdul 2026-12-08: "move fighting below penalties"): see pos(). 0: the cartridge's nine lines */
uint8_t setup_fight_line;
uint8_t fight_opt_kept;                                  /* (native/menuopts.c: FightOpt came from the player's last setup) */
/* The host's Link line ($14, the menu's last: an extension's, native/ext.h ext_link_*), there while setup_link_want and its hooks are
 * set, taken at the screen's start: its value setup_link_text's, Left / Right setup_link_hook (the host's screen to link computers).
 * With it and no Fighting line, $12 is a line not there. 0: none */
uint8_t setup_link_want, setup_link_line;
struct Text (*setup_link_text)(void);
void (*setup_link_hook)(int16_t d2);
#define LAST_LINE (setup_link_line ? 0x14 : setup_fight_line ? 0x12 : 0x10)
/* A line's place in the menu (its position, 0 .. LAST_LINE in steps of 2, as d7 steps) and the line at a place: the lines' own
 * order, but with the Fighting line on it comes under Penalties ($E), so place $10 is Fighting ($12) and $12 Line Changes ($10).
 * The two swap, so one function goes both ways. */
static uint16_t pos(uint16_t line)
{
    if (setup_fight_line && (line == 0x10 || line == 0x12)) return (uint16_t)(line ^ 0x02);
    return line;
}
#define AT(p) pos(p)
#define XMODE (setup_extra_mode && !RULE(RULE_SEASON))        /* (the host's sixth play mode: not with the season's modes 5-11) */
#define SEASONMODE() (RULE(RULE_SEASON) && (int16_t)g.OptPlayMode > 4)   /* (SEASON=1: Game With Trades ... Release Players) */
/* a line the menu leaves out (d7 2 .. $10; Play Mode and the host's Rosters line are always there) */
int setup_line_hidden(uint16_t line)
{
    if ((int16_t)line < 2 || (int16_t)line > LAST_LINE) return 0;
    if (line == 0x12 && !setup_fight_line) return 1;      /* (the Link line without the Fighting line) */
    if (line == 0x14) return 0;                           /* (the Link line: in every mode) */
    if (setup_no_players && line == 2) return 1;
    if (!setup_mode_lines) return 0;
    int16_t m = (int16_t)g.OptPlayMode;
    if (line == 0x12 && m == 4) return 1;                 /* (no fights in a shootout) */
    if (SEASONMODE()) {                                   /* (setup95.asm FixModeOptions: setuplines / setupshown) */
        if (m == 8) return line > 6 || line == 2;          /* Trade Players: the two teams */
        if (m != 5) return 1;                              /* New / Continue Season, Create, Sign, Release: Play Mode alone */
    }
    if (m == 1 && line == 2) return 1;                     /* continued playoffs: the saved players */
    if (m == 4 && (line == 8 || line >= 0xC)) return 1;    /* shootout: no period, its records, penalties and lines off */
    if (g.OptNOP == 0 && (line == 0xA || line == 0xC)) return 1;   /* demo: auto goalies, no records */
    if (line == 0xC && (int16_t)g.ValidSRAM < 0) return 1;  /* no battery: no records */
    return 0;
}
static unsigned hidden_mask(void) { unsigned m = 0; for (uint16_t l = 2; l <= LAST_LINE; l += 2) if (setup_line_hidden(l)) m |= 1u << (l / 2); return m; }
static int any_hidden(void) { return hidden_mask() != 0; }
static unsigned shown_mask;                               /* (the lines left out as the names were printed last) */
static int vis(uint16_t line)                            /* (the line's place in the menu) */
{
    if (setup_rosters_line && line == 1) return 1;
    int n = 0;
    for (uint16_t p = 0; p < pos(line) && p <= LAST_LINE; p += 2) n += !setup_line_hidden(AT(p));
    return n + (setup_rosters_line && (int16_t)line >= 2);
}
int setup_lines_shown(void)                              /* (the lines in the menu, the Rosters line too) */
{
    return vis((uint16_t)(LAST_LINE + 2));
}
static int last_first(void)                              /* (setupfirstline's most) */
{
    int n = setup_lines_shown() - rows();
    return n > 0 ? n : 0;
}
static int16_t first_shown_from(uint16_t line)           /* (the first line from d7 on in the menu, -1 none) */
{
    for (uint16_t p = pos(line); (int16_t)p <= LAST_LINE; p += 2) if (!setup_line_hidden(AT(p))) return (int16_t)AT(p);
    return -1;
}

/* optsetup94.asm:GameSetUp. The setup screen: the line data and the saved playoff state, the
 * modes' start changes undone (SetupStart), the screen (setoptions), random teams after a demo,
 * the playoff tree, then the menu until Start (SetupStart) or six minutes (SetupDemo). From
 * Opening2. */
void GameSetUp(void)
{
    if (RULE(RULE_SEASON)) { season_game_setup(); return; }   /* (jmp (GameSetUpSeason).l: a season game skips the menu) */
    GameSetUpMenu();
}
/* optsetup94.asm:GameSetUpMenu (SEASON=1: the menu's own start, after the season's jump) */
void GameSetUpMenu(void)
{
    setup_rosters_line = setup_rosters_want && setup_rosters_text && setup_rosters_hook;
    setup_fight_line = (uint8_t)(RULE(RULE_FIGHT) != 0);
    setup_link_line = setup_link_want && setup_link_text && setup_link_hook;
    if (RULE(RULE_FIGHT) && !fight_avail() && !fight_opt_kept) fight_opt_set(fight_opt_of(RULE(RULE_FIGHT)));   /* (first time, none kept: the Game page's style) */
    if (RULE(RULE_FIGHT) || fight_avail()) fight_avail_set(RULE(RULE_FIGHT) != 0);   /* (the season's SEASON SETUP shows its line by it) */
    int fast = setup_fast && setup_rosters_line;
    setup_fast = 0;
    ReadLineData();
    ReadPassBits(pass_bits(RAM(passbits)));
    g.OptLine = g.TmpOptLine2;
    g.OptPlayMode = g.TempOptPlayMode;
    if (setup_no_players && g.OptNOP == 0) g.OptNOP = 1;       /* (no Demo from a menu line that is not there) */
    g.sflags7 &= (uint8_t)~2;
    ClearGameStats();
    ReadNameLog();
    setoptions();
    g.setupfirstline = 0;
    g.setupprevline = 0;
    PrintOptionNames();
    if (g.demoflag == 0) {                                /* after a demo: random teams */
        g.Opt1team = randomd0(rosters.teams);
        g.Opt2team = randomd0(rosters.teams);
    }
    ST_W(g.demoflag);
    if (g.OptPlayMode != 4) {
        if ((int16_t)g.OptPlayMode >= 2 && !SEASONMODE()) GoNewPlayoffs();   /* (SEASON=1: the season's lines are no playoff tree) */
        if (g.OptPlayMode == 1) GoContinuePlayoffs();
    }
    uint16_t d7 = MoveMenuFrame(0, fast && g.OptPlayMode != 1 ? 1 : 0);   /* the frame on line 0 (the host's change of rosters: on its line) */
    FixModeOptions(d7);
    g.setuphome = g.HomeTeam;
    g.logoteam = g.HomeTeam;
    DrawHomeBlock();
    g.setupvis = g.VisTeam;
    g.logoteam = g.VisTeam;
    DrawVisBlock();
    g.palcount = 0x18;
    g.disflags &= (uint16_t)~HI(dfng);                    /* fade the screen in */
    for (;;) {
        if (setup_options_hook) setup_options_hook(SETUP_OPTS_MENU);   /* (the host's: kept for the next run) */
        if (setup_no_players && g.OptNOP == 0) g.OptNOP = 1;   /* (no Players line, so never Demo: the playoffs' saved state, a demo
                                                         * before or the host's options can bring 0 back, and the menu then
                                                         * skipped Goalies and User Records as Demo does, and in a shootout
                                                         * stopped at Team 2: Abdul 2026-11-30) */
        if (g.OptPlayMode == 4) {                         /* Shootout: line changes, penalties and user records off */
            g.OptLine = 1;
            g.OptPen = 0;
            g.OptUserRec = 1;
        }
        uint16_t d1 = ReadSetupPads();
        if (d1 == 0) { SetupDemo(); return; }
        if (d1 & 0x80) { SetupStart(); return; }
        int16_t d0;
        int16_t after = first_shown_from(2);              /* (the first line under the Rosters line) */
        if ((d1 & 3) && setup_rosters_line && g.OptPlayMode != 1 && (((d1 & 2) && d7 <= 1) || ((d1 & 1) && d7 >= 1 && (int16_t)d7 <= after))) {
            int16_t to = d1 & 2 ? (d7 == 0 ? 1 : after < 0 ? 1 : after) : (d7 == 1 ? 0 : 1);   /* (the Rosters line, between Play Mode and Players) */
            d7 = MoveMenuFrame(d7, (int16_t)(to - (int16_t)d7));
            FixModeOptions(d7);
            continue;
        }
        if (d1 & 2) {                                     /* down: the next line, past those that do not apply */
            d0 = g.OptNOP == 0 && d7 == 8 ? 4 : 2;
            if (g.OptPlayMode != 4 && g.OptNOP == 0 && d7 == 8) d0 = 6;
            else if (d7 == 6 && g.OptPlayMode == 4) d0 = g.OptNOP != 0 ? 4 : 0;
            else if (d7 == 0xA) {
                if (g.OptPlayMode == 4) d0 = 0;
                else if ((int16_t)g.ValidSRAM < 0) d0 = 4;
            }
            d7 = MoveMenuFrame(d7, d0);
            FixModeOptions(d7);
            continue;
        }
        if (d1 & 1) {                                     /* up: the same skips */
            if (g.OptNOP == 0 && d7 == 0xC) {
                d0 = -4;
            } else {
                d0 = -2;
                if (g.OptPlayMode != 4 && g.OptNOP == 0 && d7 == 0xE) {
                    d7 = MoveMenuFrame(d7, -6);
                    FixModeOptions(d7);
                    continue;
                }
            }
            if (d7 == 0xA && g.OptPlayMode == 4) d0 = -4;
            else if (d7 == 0xE && (g.OptPlayMode == 4 || (int16_t)g.ValidSRAM < 0)) d0 = -4;
            d7 = MoveMenuFrame(d7, d0);
            FixModeOptions(d7);
            continue;
        }
        int16_t d2;
        if (d1 & 8) d2 = 1;                               /* right */
        else if (d1 & 4) d2 = -1;                         /* left */
        else continue;
        if (setup_rosters_line && d7 == 1) { setup_rosters_hook(d2); continue; }   /* (the host's: the console powers on again with them) */
        if (g.OptPlayMode != 4) FigureJoy();
        ChangeOption(d7, d2);
        if (g.OptPlayMode == 4 || g.OptPlayMode == 0 || (RULE(RULE_SEASON) && (int16_t)g.OptPlayMode >= 5)) {   /* Regular Season and Shootout (and the season modes): the menu's teams */
            g.HomeTeam = g.Opt1team;
            g.VisTeam = g.Opt2team;
        }
        g.logoteam = g.HomeTeam;
        if (!(g.setupcardflags & CARD(6)) || g.setuphome != g.HomeTeam) {
            g.setuphome = g.HomeTeam;
            DrawHomeBlock();
        }
        if (!(g.setupcardflags & CARD(7)) || g.setupvis != g.VisTeam) {
            g.setupvis = g.VisTeam;
            g.logoteam = g.VisTeam;
            DrawVisBlock();
            g.logoteam = g.HomeTeam;
        }
        FixModeOptions(d7);
    }
}

/* optsetup94.asm:GoNewPlayoffs. New playoffs: NewPO. */
void GoNewPlayoffs(void)
{
    NewPO();
}

/* optsetup94.asm:GoContinuePlayoffs. Continue playoffs: ContinuePlayoffs. */
void GoContinuePlayoffs(void)
{
    ContinuePlayoffs();
}

/* optsetup94.asm:MoveMenuFrame. Move the frame from line d7 by d0 (+-2 a line): scroll the six
 * lines shown (setupfirstline 0-3; setupprevline the one before, sflags5 bit 2 on a scroll),
 * skip line 1-3 in continued playoffs and Team 2 in new playoffs, redraw the menu background
 * under the old frame and draw the new one -> d7 = the new line. */
uint16_t MoveMenuFrame(uint16_t d7, int16_t d0)
{
    for (;;) {
        g.sflags5 &= (uint8_t)~4;
        if (d0 < 0 && vis(d7) == (int16_t)g.setupfirstline) {   /* up past the first line shown */
            g.setupprevline = g.setupfirstline;
            g.sflags5 |= 4;
            if ((int16_t)--g.setupfirstline < 0) g.setupfirstline = 0;
        }
        g.TempWord1 = d7;
        uint16_t p = (uint16_t)(pos(d7) + d0);           /* (d0 steps places in the menu: pos) */
        if (d0 != 0) while ((int16_t)p >= 2 && (int16_t)p <= LAST_LINE && setup_line_hidden(AT(p))) p = (uint16_t)(p + (d0 > 0 ? 2 : -2));   /* (lines not there) */
        if ((int16_t)p < 0) p = 0;
        d7 = (int16_t)p <= LAST_LINE ? AT(p) : p;
        if (d0 >= 0 && vis(d7) - (int16_t)g.setupfirstline > rows() - 1) {   /* down past the last (the cartridge asks before it takes */
            g.setupprevline = g.setupfirstline;                              /*  a step past the last line back: Down there sets the */
            g.sflags5 |= 4;                                                  /*  scroll bit, the first line clamped where it was) */
            g.setupfirstline++;
            if (vis(d7) - (int16_t)g.setupfirstline > rows() - 1) g.setupfirstline++;
            if ((int16_t)g.setupfirstline > last_first()) g.setupfirstline = (uint16_t)last_first();
        }
        if ((int16_t)p >= LAST_LINE + 2) p = setup_no_players || setup_mode_lines ? pos(g.TempWord1) : (uint16_t)(p - d0);   /* past the last line there: where it was */
        d7 = (int16_t)p <= LAST_LINE ? AT(p) : p;
        if (!(g.sflags5 & 4)) g.setupprevline = g.setupfirstline;
        if (g.OptPlayMode == 1 && d7 != 0 && d7 <= 6) continue;
        if ((int16_t)g.OptPlayMode >= 2 && g.OptPlayMode != 4 && !SEASONMODE() && d7 == 6) continue;
        break;
    }
    /* (the frame's line in view: a skip over lines that are not there (continued playoffs' 1 to 6, the Players line) could step past
     * the first line shown without scrolling, the Rosters line between them, and the frame went above the menu: Abdul 2026-11-30) */
    if (setup_rosters_line || any_hidden()) {
        int first = (int16_t)g.setupfirstline;
        if (vis(d7) < first) first = vis(d7);
        else if (vis(d7) - first > rows() - 1) first = vis(d7) - (rows() - 1);
        if (first > last_first()) first = last_first();
        if (first < 0) first = 0;
        if (first != (int16_t)g.setupfirstline) {
            if (!(g.sflags5 & 4)) g.setupprevline = g.setupfirstline;
            g.sflags5 |= 4;
            g.setupfirstline = (uint16_t)first;
        }
    }
    uint16_t w, h;
    SetMenuArea(&w, &h);
    struct { uint32_t pal, map; } m = { ART(SetupMenuMap) + rd32(rom_ptr(ART(SetupMenuMap))), ART(SetupMenuMap) + rd32(rom_ptr(ART(SetupMenuMap) + 4)) };
    g.sflags6 |= HI(0);                                   /* the map only */
    dobitmap(m.pal, m.map, ART(SetupMenuMap) + 8, (uint16_t)(g.printx - 1), (uint16_t)(g.printy - 0xE), 0x17, h, g.setupmenuchars, 0);
    g.sflags6 &= (uint16_t)~HI(0);
    SetFrameRect(d7, &w, &h);
    g.printa = 0x6000;
    Framer(w, h);
    setup_line = d7;
    return d7;
}
int setup_line_row(void)
{
    return 0xE + 2 * vis(setup_line) - (int16_t)g.setupfirstline * 2 + 1;
}

/* optsetup94.asm:SetMenuArea. The menu area: printx $10, printy $E -> d0 = 23 x d1 = 13. */
void SetMenuArea(uint16_t *w, uint16_t *h)
{
    printz(str_SetMenuArea_1, sizeof str_SetMenuArea_1);
    *w = 0x17;
    *h = 0xD;
}

/* optsetup94.asm:SetFrameRect. The frame of line d3: at row $E + d3 - setupfirstline * 2,
 * -> d0 = 23 x d1 = 3, or 5 for Team 1 in the new playoffs (a two-line frame). */
void SetFrameRect(uint16_t line, uint16_t *w, uint16_t *h)
{
    printz(str_SetFrameRect_1, sizeof str_SetFrameRect_1);
    g.printy += (uint16_t)(2 * vis(line));
    g.printy -= (uint16_t)(g.setupfirstline * 2);
    *w = 0x17;
    *h = 3;
    if ((int16_t)g.OptPlayMode < 2 || g.OptPlayMode == 4 || SEASONMODE() || line != 4) return;
    *h = 5;
}

/* optsetup94.asm:rtsSetup. The shared rts. */
void rtsSetup(void) {}

/* optsetup94.asm:FixModeOptions. What a mode does not allow: Shootout and Demo turn User
 * Records off, Demo sets both goalies to Auto Control; then the names after a scroll and the
 * values (PrintOptions) in the setup font (sflags6 bit 3). */
void FixModeOptions(uint16_t d7)
{
    if (g.OptPlayMode == 4) g.OptUserRec = 1;
    if (g.OptNOP == 0) {
        g.OptUserRec = 1;
        g.OptGoalie = 1;                                  /* (0 first, then 1) */
        g.goaliemode1 = 1;
        g.goaliemode2 = 1;
    }
    if (setup_mode_lines && hidden_mask() != shown_mask) {   /* (a mode with other lines: the names again, the menu from its top if it is shorter) */
        if ((int16_t)g.setupfirstline > last_first()) g.setupfirstline = (uint16_t)last_first();
        if (!(g.OptPlayMode == 1 && d7 != 0 && d7 <= 6)) MoveMenuFrame(d7, 0);   /* (the menu's picture again: the values gone, the frame) */
        PrintOptionNames();
    } else if (g.setupfirstline != g.setupprevline) PrintOptionNames();
    g.sflags6 |= HI(3);
    PrintOptions(d7);
    g.sflags6 &= (uint16_t)~HI(3);
}

/* optsetup94.asm:ChangeOption. Add d2 to option d7 (d2 = 0: only keep it in its range) and wrap
 * it (WrapOption). Entering Shootout keeps User Records, Penalties and Line Changes
 * (TmpOptUserRec ...) and leaving it puts them back; Team 1 in the new playoffs ranges over the
 * playoff teams; Players depends on the mode and FourWayPlay (3 is skipped in a shootout). A new
 * play mode starts its playoffs (ContinuePlayoffs, or past it when nothing is saved; NewPO). */
void ChangeOption(uint16_t line, int16_t d2)
{
    if (line == 0x12) {                                   /* (the Fighting line: Hybrid, Off, NHLPA 93, NHL 92) */
        if (setup_fight_line) fight_opt_set(WrapOption(fight_opt(), d2, 4, 0));
        return;
    }
    if (line == 0x14) {                                   /* (the host's Link line) */
        if (setup_link_line && d2 != 0) setup_link_hook(d2);
        return;
    }
    if (line == 0 && d2 != 0) {
        int16_t mode = (int16_t)(g.OptPlayMode + d2);
        if (mode < 0) mode = RULE(RULE_SEASON) ? 11 : setup_extra_mode ? 5 : 4;   /* (the host's sixth: the last; SEASON=1: Release Players) */
        if (mode == 4) {                                  /* into Shootout */
            g.TmpOptUserRec = g.OptUserRec;
            g.TmpOptPen = g.OptPen;
            g.TmpOptLine = g.OptLine;
        }
        if (g.OptPlayMode == 4) {                         /* out of it */
            g.OptUserRec = g.TmpOptUserRec;
            g.OptPen = g.TmpOptPen;
            g.OptLine = g.TmpOptLine;
        }
    }
    unsigned opt = line / 2;                              /* (line: the option's byte offset) */
    uint32_t limits = g.FourWayPlay ? SYM_OptionLimits4Way : SYM_OptionLimits;
    uint16_t lo = 0, hi = rd16(rom_ptr(limits + line)), v = g.options[opt];
    if (line == 4 || line == 6) hi = rosters.teams;        /* (the roster set's; the cartridge's table says 28) */
    if (line == 0 && XMODE) hi++;                          /* (the host's sixth play mode) */
    if (line == 0 && RULE(RULE_SEASON)) hi = 12;           /* (SEASON=1: OptionLimits' 12 play modes) */
    if (line == 8 && perlen_extra_hook) hi = (uint16_t)(hi + perlen_extra_hook());   /* (Per. Length: a host's 30 and 5 seconds) */
    if (line == 4 && g.OptPlayMode == 5 && XMODE && setup_extra_team) {   /* (its Team 1: the host's teams) */
        g.Opt1team = setup_extra_team(g.Opt1team, d2);
        if (d2 != 0) GoNewPlayoffs();
        return;
    }
    if ((int16_t)g.OptPlayMode >= 2 && g.OptPlayMode != 4 && !SEASONMODE() && line == 4) hi = rosters.playoff_teams;
    if (line == 2) {                                      /* Players */
        if (g.OptPlayMode == 4) {
            int16_t t = (int16_t)(d2 + g.OptNOP);
            if (t < 0) t += 7;
            if (t > 4) d2 = d2 < 0 ? 4 : (int16_t)(d2 + 2);
            else if ((int16_t)(d2 + g.OptNOP) == 3) d2 = d2 < 0 ? (int16_t)(d2 - 1) : (int16_t)(d2 + 1);
        }
        lo = 5;
        if (g.FourWayPlay) { hi = 0xA; lo += 2; }
        if (g.OptPlayMode == 4 || g.OptPlayMode == 0 || SEASONMODE()) { lo = 0; hi = 5; }   /* (SEASON=1: the season's lines take the exhibition's list) */
        goto more;
    }
    for (;;) {
        v = WrapOption(v, d2, hi, lo);
        if (g.FourWayPlay && line == 2) {
            if (d2 >= 0) { if (v == 9 || v == 0xA) v = 0xB; }
            else if (v == 0xA) v = 8;
        }
        g.options[opt] = v;
        if (RULE(RULE_SEASON) && season_mode_set(line, d2)) return;   /* (SEASON=1: Create Player full, no season to continue) */
        if (d2 == 0) return;
        if (g.OptPlayMode == 1 && line == 0) {
            ContinuePlayoffs();
            if ((g.gamelevel | g.bosgames) != 0) return;
            goto more;                                    /* nothing saved: on to the next mode */
        }
        if ((int16_t)g.OptPlayMode < 2 || g.OptPlayMode == 4 || SEASONMODE()) return;
        if (line == 0 || line == 4) GoNewPlayoffs();
        return;
    more:
        if (g.FourWayPlay) hi += 2;
    }
}

/* optsetup94.asm:WrapOption. d3 + d2 wrapped into d5 ... d4 - 1 -> d3. */
uint16_t WrapOption(uint16_t v, int16_t d2, uint16_t hi, uint16_t lo)
{
    v = (uint16_t)(v + d2);
    if ((int16_t)v < (int16_t)lo) v = (uint16_t)(hi - 1);
    if ((int16_t)v >= (int16_t)hi) v = lo;
    return v;
}

/* optsetup94.asm:PrintOptions. Keep each option in its range (ChangeOption, d2 = 0) and print
 * the values of the lines shown, the scroll marks and the matchup bitmaps; unless a player card
 * is up, restart the card timer. */
void PrintOptions(uint16_t d7)
{
    for (uint16_t p = 0;; p += 2) {
        uint16_t line = AT(p);                            /* (in the menu's order: pos) */
        ChangeOption(line, 0);
        if (vis(line) >= (int16_t)g.setupfirstline && !setup_line_hidden(line)) PrintOptionValue(line);
        if (line == 0 && setup_rosters_line && vis(1) >= (int16_t)g.setupfirstline) PrintOptionValue(1);
        if (p == LAST_LINE) break;
    }
    PrintScrollMarks();
    TeamIcons();
    if (!(g.setupcardflags & CARD(0))) ResetCardTimer();
}

/* optsetup94.asm:PrintOptionValue. The value of option d7 at x $11 on its row (none past row
 * $1B): the team names (PrintOptTeamName), 'N/A' for the period length of a shootout, the
 * FourWayPlay list of Players. */
void PrintOptionValue(uint16_t line)
{
    printz(str_PrintOptionValue_1, sizeof str_PrintOptionValue_1);
    g.printy -= (uint16_t)(g.setupfirstline * 2);
    g.printy += (uint16_t)(2 * vis(line));
    if ((int16_t)g.printy > 0x1B + 2 * (rows() - 6)) return;
    g.printy--;
    g.printx = 0x11;
    if ((setup_rosters_line && line == 1) || (setup_link_line && line == 0x14)) {   /* (the host's Rosters or Link line: a blank value, then its own) */
        uint16_t x = g.printx;
        print(SYM_BlankValueTxt);
        g.printx = x;
        print_p(line == 1 ? setup_rosters_text() : setup_link_text());
        return;
    }
    if (line == 0 && g.OptPlayMode == 1 && setup_continue_text && setup_continue_text().host) {   /* (the host's tournament saved: its own Continue line) */
        uint16_t x = g.printx;
        print(SYM_BlankValueTxt);
        g.printx = x;
        print_p(setup_continue_text());
        return;
    }
    if (line == 0 && (SEASONMODE() || (RULE(RULE_SEASON) && g.OptPlayMode == 0))) {   /* (SEASON=1: PlayModeValues' modes 5-11, and Regular Game) */
        print_p(season_mode_text(g.OptPlayMode));
        return;
    }
    if (line == 0 && g.OptPlayMode == 5 && XMODE && setup_extra_mode_text) {   /* (the host's sixth play mode: a blank value, then its name) */
        uint16_t x = g.printx;
        print(SYM_BlankValueTxt);
        g.printx = x;
        print_p(setup_extra_mode_text());
        return;
    }
    if (line == 4 || line == 6) { PrintOptTeamName(line); return; }
    if (line == 0x12) {                                   /* (the Fighting line: Hybrid, Off, NHLPA 93, NHL 92: the fight mod's FightValues) */
        static const uint8_t v[4][22] = { { 0, 22, 'H', 'y', 'b', 'r', 'i', 'd', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' },
                                          { 0, 22, 'O', 'f', 'f', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' },
                                          { 0, 22, 'N', 'H', 'L', 'P', 'A', ' ', '9', '3', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' },
                                          { 0, 22, 'N', 'H', 'L', ' ', '9', '2', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' } };
        print_p((struct Text){ v[fight_opt()], 0 });
        return;
    }
    uint16_t n = option(line);
    uint32_t a0 = SYM_OptionValueOffsets + (int16_t)rd16(rom_ptr(SYM_OptionValueOffsets + line)), a1;
    if (a0 == SYM_PerLengthValues && g.OptPlayMode == 4) { print(SYM_NATxt); return; }
    if (a0 == SYM_PerLengthValues && n == 4) {            /* (a host's 5 Seconds: perlen_extra_hook) */
        static const uint8_t five[] = { 0, 22, '5', ' ', 'S', 'e', 'c', 'o', 'n', 'd', 's', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
        print_p((struct Text){ five, 0 });
        return;
    }
    if (g.FourWayPlay && line == 2) a0 += 0xB0;           /* the 4 Way Play Players list */
    do { a1 = a0; a0 += (uint32_t)(int16_t)rd16(rom_ptr(a0)); } while (n-- != 0);
    print(a1);
}

/* optsetup94.asm:PrintScrollMarks. At x 2: '}' at row $19 when lines follow below, '{' at row
 * $F when lines are above, else a space. */
void PrintScrollMarks(void)
{
    g.printy = 0x19;
    uint32_t a1 = SYM_ScrollClearTxt;
    if ((int16_t)g.setupfirstline != last_first() && g.OptPlayMode != 4) a1 = SYM_ScrollDownTxt;
    g.printx = 2;
    print(a1);
    a1 = SYM_ScrollClearTxt;
    g.printy = 0xF;
    if (g.setupfirstline != 0) a1 = SYM_ScrollUpTxt;
    g.printx = 2;
    print(a1);
}

/* optsetup94.asm:PrintOptTeamName. A blank value, then team d3 of option d7 (its city; the full
 * names of the two New York teams). A roster set of its own says which names (its option_name): the
 * cartridge's code knows its New York teams by number. */
void PrintOptTeamName(uint16_t line)
{
    uint16_t x = g.printx;
    print(SYM_BlankValueTxt);
    g.printx = x;
    uint16_t team = option(line);
    const struct RosterTeam *T = rosters_team(team);
    struct Text a1 = roster_text(&T->city);
    if (T->option_name.s[1] != 0) a1 = roster_text(&T->option_name);   /* (a roster set's own) */
    else if (team == 0xE) a1 = (struct Text){ NULL, SYM_RangersTxt };
    else if (team == 0xD) a1 = (struct Text){ NULL, SYM_IslandersTxt };
    print_p(a1);
}

/* optsetup94.asm:PrintOptionNames. The option names (OptionNames) at x 3, two rows apart from
 * row $F - setupfirstline * 2; only rows $F-$19 are printed. */
void PrintOptionNames(void)
{
    g.sflags6 |= HI(3);
    shown_mask = hidden_mask();
    uint32_t names[9];                                    /* (the cartridge's nine names, each where it starts: the menu's order is not theirs, pos) */
    names[0] = SYM_OptionNames;
    for (int i = 1; i < 9; i++) names[i] = names[i - 1] + (uint32_t)(int16_t)rd16(rom_ptr(names[i - 1]));
    g.printy = (uint16_t)(0xF - g.setupfirstline * 2);
    for (int name = 0;; g.printy += 2, name++) {          /* (name: the place in the menu) */
        int ln = name <= 10 ? AT((uint16_t)(2 * name)) / 2 : name;   /* (the line there) */
        if (setup_rosters_line && name == 1) {            /* (the host's Rosters line, before Players) */
            if ((int16_t)g.printy >= 0xF && (int16_t)g.printy <= 0x19 + 2 * (rows() - 6)) {
                static const uint8_t word[] = { 0, 16, 'R', 'o', 's', 't', 'e', 'r', 's', ' ', ' ', ' ', ' ', ' ', 0, 0 };   /* (a String: its length word, the
                                                     * letters, a 0; spaces to the longest name's length, as the cartridge's names
                                                     * are: a scroll printed it over Play Mode and left "Rostersde") */
                g.printx = 3;
                g.printa = 0;
                g.printm = 0;
                printsmall_p((struct Text){ word, 0 });
            }
            g.printy += 2;
        }
        if (ln == 10 && setup_link_line) {              /* (the host's Link line, the last) */
            if ((int16_t)g.printy < 0xF) continue;
            if ((int16_t)g.printy > 0x19 + 2 * (rows() - 6)) break;
            static const uint8_t word[] = { 0, 16, 'L', 'i', 'n', 'k', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', 0, 0 };
            g.printx = 3;
            g.printa = 0;
            g.printm = 0;
            printsmall_p((struct Text){ word, 0 });
            continue;
        }
        if (ln == 9 && (setup_fight_line || setup_link_line)) {   /* (the Fighting line, under Penalties: pos) */
            if (setup_line_hidden(0x12)) { g.printy -= 2; continue; }
            if ((int16_t)g.printy < 0xF) continue;
            if ((int16_t)g.printy > 0x19 + 2 * (rows() - 6)) break;
            static const uint8_t word[] = { 0, 16, 'F', 'i', 'g', 'h', 't', 'i', 'n', 'g', ' ', ' ', ' ', ' ', ' ', 0 };   /* (as long as the cartridge's names) */
            g.printx = 3;
            g.printa = 0;
            g.printm = 0;
            printsmall_p((struct Text){ word, 0 });
            continue;
        }
        if (name > (setup_link_line ? 10 : setup_fight_line ? 9 : 8)) {          /* (fewer lines than rows: the rows under the last blank) */
            if (!setup_mode_lines) break;
            static const uint8_t blank[] = { 0, 16, ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', 0, 0 };
            for (; (int16_t)g.printy <= 0x19 + 2 * (rows() - 6); g.printy += 2) {
                if ((int16_t)g.printy < 0xF) continue;
                g.printx = 3; g.printa = 0; g.printm = 0;
                printsmall_p((struct Text){ blank, 0 });
                uint16_t y = g.printy;                    /* (and its value: past the cartridge's six rows MoveMenuFrame's picture is not) */
                printz(str_PrintOptionValue_1, sizeof str_PrintOptionValue_1);
                g.printy = (uint16_t)(g.printy + y - 0xF - 1);
                g.printx = 0x11;
                print(SYM_BlankValueTxt);
                g.printy = y;
            }
            break;
        }
        if (setup_line_hidden((uint16_t)(2 * ln))) { g.printy -= 2; continue; }   /* (a line not there: its name is passed over) */
        if ((int16_t)g.printy < 0xF) continue;
        if ((int16_t)g.printy > 0x19 + 2 * (rows() - 6)) break;
        g.printx = 3;
        g.printa = 0;
        g.printm = 0;
        printsmall(names[ln]);
    }
    g.sflags6 &= (uint16_t)~HI(3);
}

/* the dobitmap arguments of a picture: its palettes and map from the two offsets at its start */
static uint32_t pic_pal(uint32_t img) { return img + rd32(rom_ptr(img)); }
static uint32_t pic_map(uint32_t img) { return img + rd32(rom_ptr(img + 4)); }

/* optsetup94.asm:setoptions. Build the setup screen, with its own vblank (VBlank_SetOptions)
 * and the graphics held back (dfng): the team bitmap tiles (LoadSetupTiles), the framer, small
 * font and setup font tiles, the screen and menu bitmaps, the logo box tiles, the sprites. */
void setoptions(void)
{
    static const uint8_t framer[8] = { 0x03, 0x56, 0x75, 0x64, 0x89, 0xAB, 0xCD, 0xEF };
    static const uint8_t font[8] = { 0x0F, 0xC0, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF };
    static const uint8_t font2[8] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF };
    static const uint8_t logobox[8] = { 0x03, 0x41, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF };
    g.VBint = SYM_VBlank_SetOptions;
    cpu_set_sr(0x2500);
    g.disflags &= (uint16_t)~HI(dfok);
    g.disflags |= HI(dfng);
    g.disflags &= (uint16_t)~HI(df32c);
    g.VSCRLPM = 0;
    g.VSPRITES = 0xB400;
    g.maps[2].vram = 0xB800;
    g.maps[2].colshift = 5;
    g.maps[1].vram = 0xC000;
    g.maps[1].colshift = 6;
    g.maps[0].vram = 0xE000;
    g.maps[0].colshift = 6;
    setVram(0);
    orjoy();
    uint16_t c = LoadSetupTiles();
    g.framercset = c;
    c = DecompressGraphicsWithRemap(ART(SetupFramerMap) + 8, c, rom_find(SYM_setoptions, SYM_ReadSetupPads, framer, 8));
    g.smallfontchars = c;
    c = DecompressGraphicsWithRemap(ART(SmallFontMap) + 8, c, rom_find(SYM_setoptions, SYM_ReadSetupPads, font, 8));
    g.setupfontchars = c;
    c = DecompressGraphicsWithRemap(ART(PrintFont2Map) + 8, c, rom_find(SYM_setoptions, SYM_ReadSetupPads, font2, 8));
    printz(str_setoptions_1, sizeof str_setoptions_1);
    eraser(0x28, 0x1C, 0x7FF);
    printz(str_setoptions_2, sizeof str_setoptions_2);
    c = dobitmap(pic_pal(ART(GameSetUpMap)), pic_map(ART(GameSetUpMap)), ART(GameSetUpMap) + 8, 0, 0, 0x28, 0x1C, c, 0xD);
    g.vispicchars = c;
    c += 0x24;
    printz(str_setoptions_3, sizeof str_setoptions_3);
    c = dobitmap(pic_pal(ART(GameSetUpMap2)), pic_map(ART(GameSetUpMap2)), ART(GameSetUpMap2) + 8, 0, 0, 0x28, 4, c, 0);
    printz(str_setoptions_4, sizeof str_setoptions_4);
    g.setupmenuchars = c;
    c = dobitmap(pic_pal(ART(SetupMenuMap)), pic_map(ART(SetupMenuMap)), ART(SetupMenuMap) + 8, 0, 0, 0x26, 0xD, c, 0);
    g.homepicchars = c;
    c += 0x24;
    g.logobox1chars = c;
    c = DecompressGraphicsPlain(ART(LogoBoxMap) + 8, c);
    g.logobox2chars = c;
    c = DecompressGraphicsWithRemap(ART(LogoBoxMap) + 8, c, rom_find(SYM_setoptions, SYM_ReadSetupPads, logobox, 8));
    defaultsprites_0(c);
    sortobj(0)->OldXpos = 0x28;
    sortobj(6)->OldXpos = 0x28;
    ST_W(g.teams[0].tmshots);
    ST_W(g.teams[1].tmshots);
}

/* optsetup94.asm:ReadSetupPads. Each frame for up to $5460 frames (six minutes): the pads (four
 * with FourWayPlay) with key repeat -> d1 = the first presses other than C (0 at the end). C
 * brings the next player card sooner (setupcardflags bit 5). After a player card, a team block
 * left without its logo is drawn again. In the first $E10 frames, and while a card is up, the
 * player cards run (PlayerCardTimer); otherwise their timer restarts. */
uint16_t ReadSetupPads(void)
{
    uint16_t d6 = 0x5460, d1 = 0;
    do {
        while ((uint16_t)(g.Vcount - g.OldVcount) == 0) hal_wait_vblank();
        g.OldVcount = g.Vcount;
        g.setupcardflags &= (uint16_t)~CARD(5);
        UpdateRosterPlayers();
        uint16_t d0, d2, d3;
        ReadJoy1(&d0, &d1, &d2, &d3);
        ProcessInputWithRepeat(&d1, d2, d3);
        if (d1) {
            if (!(d1 & 0x20)) return d1;
            if (d2 & 0x20) g.cardtimer = 0x53;
            g.setupcardflags |= CARD(5);
        }
        ReadJoy2(&d0, &d1, &d2, &d3);
        ProcessInputWithRepeat(&d1, d2, d3);
        if (d1) {
            if (!(d1 & 0x20)) return d1;
            g.setupcardflags |= CARD(5);
        }
        if (g.FourWayPlay) {
            ReadJoy3(&d0, &d1, &d2, &d3);
            ProcessInputWithRepeat(&d1, d2, d3);
            if (d1) {
                if (!(d1 & 0x20)) return d1;
                g.setupcardflags |= CARD(5);
            }
            ReadJoy4(&d0, &d1, &d2, &d3);
            ProcessInputWithRepeat(&d1, d2, d3);
            if (d1) {
                if (!(d1 & 0x20)) return d1;
                g.setupcardflags |= CARD(5);
            }
        }
        if (!((g.setupcardflags & CARD(6)) && (g.setupcardflags & CARD(7)))) {   /* a logo missing (after a card) */
            if (g.setupcardflags & CARD(6)) {
                g.logoteam = g.setupvis;
                DrawVisBlock();                           /* (which sets bit 7: the home block follows) */
            }
            if (g.setupcardflags & CARD(7)) {
                g.logoteam = g.setuphome;
                DrawHomeBlock();
            }
        }
        if ((int16_t)d6 > 0x4650 || (g.setupcardflags & CARD(0))) PlayerCardTimer();
        else ResetCardTimer();
    } while (d6-- != 0);
    return d1;
}

/* optsetup94.asm:SetupDemo. No press for six minutes: the demo (demoflag clear, a new seed,
 * Regular Season, Demo, line changes and penalties on); falls into SetupStart. */
void SetupDemo(void)
{
    g.demoflag = 0;
    uint16_t hi = vdp_hv16();                             /* a new seed from the HV counter: its high word first */
    g.seed = (uint32_t)hi << 16 | vdp_hv16();
    g.OptPlayMode = 0;
    g.OptNOP = 0;
    g.OptLine = 0;
    g.OptPen = 1;
    SetupStart();
}

/* optsetup94.asm:SetupStart. Start: the Goalies option to both teams, pojoy, a new seed;
 * OptLine and OptPlayMode kept in TmpOptLine2 / TempOptPlayMode while Auto line changes play as
 * On (sflags7 bit 4) and Shootout as Regular Season (gmode2 bit 0, ClearShootout); then the
 * playoff tree (MakeTree). */
void SetupStart(void)
{
    g.goaliemode1 = g.OptGoalie;
    g.goaliemode2 = g.OptGoalie;
    UpdatePlayoffLevel();
    uint16_t hi = vdp_hv16();                             /* a new seed from the HV counter: its high word first */
    g.seed = (uint32_t)hi << 16 | vdp_hv16();
    g.TmpOptLine2 = g.OptLine;
    if (g.OptLine == 2) {
        g.OptLine = 0;
        g.sflags7 |= 0x10;
    }
    g.TempOptPlayMode = g.OptPlayMode;
    if (g.OptPlayMode == 4) {
        g.OptPlayMode = 0;
        g.gmode2 |= HI(0);
        ClearShootout();
    }
    if (RULE(RULE_SEASON) && season_setup_start()) return;   /* (SEASON=1: the season's modes) */
    MakeTree();
}

/* the colour table LoadSetupTiles remaps the visitors' TeamBitmaps with (its 68k address) */
uint32_t SetupTilesRemap(void)
{
    static const uint8_t table[8] = { 0x03, 0x41, 0x25, 0x67, 0x89, 0xAB, 0xCD, 0xEF };
    return rom_find(SYM_LoadSetupTiles, SYM_UpdateRosterPlayers, table, 8);
}

/* optsetup94.asm:LoadSetupTiles. The TeamBitmaps tiles from char 2, then again remapped
 * (teambitmapchars) -> d4 = the char after them. */
uint16_t LoadSetupTiles(void)
{
    uint16_t c = DecompressGraphicsPlain(ART(TeamBitmaps) + 8, 2);
    g.teambitmapchars = c;
    return DecompressGraphicsWithRemap(ART(TeamBitmaps) + 8, c, SetupTilesRemap());
}

/* optsetup94.asm:UpdateRosterPlayers. Empty. */
void UpdateRosterPlayers(void) {}

/* optsetup94.asm:EraseCard. If a player card is up (cleared here, and both logos forgotten):
 * erase its logo box (8 x 8) and its text box (25 x 8). */
void EraseCard(void)
{
    if (!(g.setupcardflags & CARD(0))) return;
    g.setupcardflags &= (uint16_t)~(CARD(0) | CARD(6) | CARD(7));
    printz(str_EraseCard_1, sizeof str_EraseCard_1);
    g.printy = 5;
    if (g.setupcardflags & CARD(1)) {                     /* the visitors' card: on the left */
        g.printx = 3;
        eraser(8, 8, 0x7FF);
        printz(str_EraseCard_2, sizeof str_EraseCard_2);
        g.printx = 0xB;
    } else {
        g.printx = 0x1C;
        eraser(8, 8, 0x7FF);
        printz(str_EraseCard_3, sizeof str_EraseCard_3);
        g.printx = 3;
    }
    g.printy = 5;
    eraser(0x19, 8, 0x7FF);
}

/* optsetup94.asm:DrawHomeBlock. The home team block: the card erased, the logo box and the
 * HomeTeam logo (logoteam) at x $19. */
void DrawHomeBlock(void)
{
    EraseCard();
    g.setupcardflags |= CARD(2) | CARD(6);
    LogoBoxHome();
    if (g.setupcardflags & CARD(3)) {
        g.setupcardflags &= (uint16_t)~CARD(3);
        printz(str_DrawHomeBlock_1, sizeof str_DrawHomeBlock_1);
        g.printx = 8;                                     /* (set up for an erase it does not make) */
        g.printy = 5;
    }
    printz(str_DrawHomeBlock_2, sizeof str_DrawHomeBlock_2);
    g.printx = 0x19;
    DrawTeamLogo();
}

/* optsetup94.asm:DrawVisBlock. The same for the visitors: the logo box, the logo at x 9. */
void DrawVisBlock(void)
{
    EraseCard();
    g.setupcardflags |= CARD(3) | CARD(7);
    LogoBoxVis();
    if (g.setupcardflags & CARD(2)) {
        g.setupcardflags &= (uint16_t)~CARD(2);
        printz(str_DrawVisBlock_1, sizeof str_DrawVisBlock_1);
        g.printx = 0x18;                                  /* (the same) */
        g.printy = 5;
    }
    printz(str_DrawVisBlock_2, sizeof str_DrawVisBlock_2);
    g.printx = 9;
    DrawTeamLogo();
}

/* optsetup94.asm:DrawTeamLogo. The logo of team logoteam at printx, y 6 (6 x 6), with its
 * colours in colour family 1 (home) or 2 (visitors), the rest of the palettes kept; then $B4
 * frames before a player card. */
void DrawTeamLogo(void)
{
    g.carddelay = 0xB4;
    g.printy = 6;
    int home = (g.setupcardflags & CARD(2)) != 0;
    uint16_t chars = home ? g.homepicchars : g.vispicchars, team = g.logoteam;
    uint32_t bmp = rosters_team(team)->logo;
    uint16_t keep[4];                                     /* (colours $11-$14 kept) */
    for (int i = 0; i < 4; i++) keep[i] = g.palfadenew[0x11 + i];
    logo_colours(team, home ? 2 : 4);
    dobitmap(0, pic_map(bmp), bmp + 8, 0, 0, 6, 6, chars, 0);
    for (int i = 0; i < 4; i++) g.palfadenew[0x11 + i] = keep[i];
    g.palcount = 0x64;
}

/* optsetup94.asm:LogoBoxRight. The logo box at x $1C (logobox1chars). */
void LogoBoxRight(void)
{
    g.printx = 0x1C;
    DrawLogoBox(g.logobox1chars);
}

/* optsetup94.asm:LogoBoxHome. The logo box at x $18 (home block). */
void LogoBoxHome(void)
{
    g.printx = 0x18;
    DrawLogoBox(g.logobox1chars);
}

/* optsetup94.asm:LogoBoxLeft. The logo box at x 3 (logobox2chars). */
void LogoBoxLeft(void)
{
    g.printx = 3;
    DrawLogoBox(g.logobox2chars);
}

/* optsetup94.asm:LogoBoxVis. The logo box at x 8 (visitors block). */
void LogoBoxVis(void)
{
    g.printx = 8;
    DrawLogoBox(g.logobox2chars);
}

/* optsetup94.asm:DrawLogoBox. The LogoBoxMap box (8 x 8) at printx, y 5 from chars d4. */
void DrawLogoBox(uint16_t chars)
{
    g.printa = 0;
    g.printy = 5;
    g.sflags6 |= HI(0);
    dobitmap(pic_pal(ART(LogoBoxMap)), pic_map(ART(LogoBoxMap)), ART(LogoBoxMap) + 8, 0, 0, 8, 8, chars, 0);
    g.sflags6 &= (uint16_t)~HI(0);
}
