/* hockey94.asm: main game code. Starts the game, runs the game loop from the opening faceoff
 * to the end of each period, handles the events that happen every so often and keeps the
 * clock. It also runs the pause mode and its screen, and the start of the game from power on (Begin,
 * StartGame). */
#include <string.h>
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "symbols_gen.h"
#include "view.h"
#include "hockey_tables_gen.h"
#include "hockey_strings_gen.h"

#define PFLAG(o, b) ((o)->pflags & (1 << (b)))

/* hockey94.asm:VBjsr. The vblank interrupt: jump to the handler in VBint. */
void VBjsr(void) { call68k(g.VBint); }

/* hockey94.asm:Begin. The cold start from Start: clear the game's RAM ($B000-$DEF3), note PAL,
 * start the sound, look for the 4 Way Play adaptor, the EA Sports screen, save RAM, the line
 * data, the attract screen, the default options, then the title (Opening). */
void Begin(void)
{
    cpu_set_sr(0x2700);
    ram_fill(RAM(VSCRLPM), 0, (RULE(RULE_SEASON) ? season_begin_clear_end() : 0xDEF4) - RAM_OFF_VSCRLPM);   /* (SEASON=1: the season's state through $E11C) */
    if (RULE(RULE_SEASON)) season_begin();
    uint8_t *palflag = g.PALflag;
    wr16(palflag, 0);
    g.PalMode = vdp_status() & 1;                         /* status bit 0: PAL (50 Hz) */
    if (g.PalMode) palflag[0] = (uint8_t)(palflag[0] | 1);
    p_initialZ80();
    p_turnoff();
    p_music_vblank();
    KillCrowd();
    Detect4WayPlay();
    g.PadControlBits34 = 0xFFFF;
    EASportsScreen();
    InitSaveRAM();
    ReadLineData();
    HiScoreScreen();
    DefaultMenus();
    if (setup_options_hook) setup_options_hook(SETUP_OPTS_POWER_ON);   /* (the host's: the options chosen last time) */
    g.TmpOptLine2 = g.OptLine;
    g.TempOptPlayMode = g.OptPlayMode;
    orjoy();                                              /* forget the presses so far */
    Opening();
}

/* hockey94.asm:StartGame. A new game: the presses counted, 30 second periods when pad 1 holds
 * Start+A+C, offsides, the shot buffer, the team stats (hot / cold tables in a shootout), the
 * scores, the rink, the crowd record, then the intermission into the first period. Does not
 * return. */
void StartGame(void)
{
    if (pa_hook) pa_hook(PA_QUIET, NULL, 0, 0, 0);       /* (the rink announcer: nothing left over from before) */
    ST_W(g.arenaanim);
    g.homepresses = 0;
    g.awaypresses = 0;
    g.homedirpresses = 0;
    g.awaydirpresses = 0;
    uint16_t d0, d1, d2, d3;
    ReadJoy1(&d0, &d1, &d2, &d3);
    if ((uint8_t)d3 == 0xE0) g.Optperlen = 3;   /* (the secret 30 seconds) */
    g.gmode = 0;
    if (g.OptPen == 1) g.gmode |= 1 << gmoffs;
    if ((int16_t)g.OptPlayMode > 1) ClearShotData();
    clearTeamStats();
    if (g.gmode2 & HI(0)) {
        Create_HotCold_Table(team_struct(0));
        Create_HotCold_Table(team_struct(1));
    }
    g.ScoreSumbytes = 0;
    g.PenSumLength = 0;
    if (RULE(RULE_N4W_FIGHT_MOMENTUM)) fight_momentum_clear();                            /* (rules: NOSE4Web's fight momentum: none won yet) */
    if (DF_ON()) df_game_start();                         /* (RULE_DIFFICULTY: the play modes' steps kept in save RAM, mods/difficulty) */
    g.gsp = 0;
    g.ChkCnt = 0;
    restoreteams();
    InitScores();
    setupice();
    LoadCrowdRec();
    PeriodOver_sp();
}

/* hockey94.asm:ClearShotData. Clear $E4 words at outputbuffer. */
void ClearShotData(void)
{
    ram_fill(RAM(outputbuffer), 0, (RULE(RULE_CD_CLEARSHOT) ? 0x72 : 0xE4) * 2);   /* (0xE4 words: outputbuffer and what follows; rules: the Sega CD's $72, the buffer and marker) */
}

/* hockey94.asm:restoreteams. Put both teams' rosters on the bench. */
void restoreteams(void)
{
    for (int t = 0; t < 2; t++) {
        struct Team *tm = team_struct(t);
        tm->tmap = 6;
        for (int16_t d0 = 0x32; d0 >= 0; d0 -= 2) tm->tmpdst[d0 / 2] = 0xFFFE;
        if (RULE(RULE_SEASON)) season_restore_team(tm);   /* (SEASON=1: SetSeasonInjuries) */
    }
}

/* hockey94.asm:ResetClock. Set the period length and stop the clock; the late game song
 * trigger time is a random moment in the second half. */
void ResetClock(void)
{
    uint16_t d0 = GetPeriodTime();
    if ((int16_t)g.gsp >= 3 && g.OptPlayMode == 0) {
        d0 = (uint16_t)N4W(RULE_N4W_OT_LENGTH, 10 * 60);  /* overtime is always 10:00 (rules: NOSE4Web's overtime length) */
        if (RULE(RULE_SEASON)) d0 = season_ot_clock(d0);  /* (SEASON=1, LEAGUE=32: a shootout league's 5:00) */
    }
    g.gameclock = d0;
    g.PerTimeTotal = d0;
    g.periodendtime = d0;
    d0 = (uint16_t)((int16_t)d0 >> 1);
    d0 = randomd0(d0);
    g.periodendtime -= d0;
    g.gmode |= 1 << gmclock;
}

/* hockey94.asm:GetPeriodTime. The period length in seconds for the option. */
/* GetPeriodTime. Return d0 = period length in seconds for the period length option */
uint16_t GetPeriodTime(void)
{
    uint16_t t = period_time_hook ? period_time_hook() : 0;   /* (a host's debug period length, seconds; 0 the option's) */
    if (t) return t;
    return periodtimes[g.Optperlen];
}

/* StartPer after the stack reset */
static void start_period(void)
{
    p_turnoff();
    setupice();
    ResetClock();
    g.PadControlBits |= 0xF000;
    ST_W(g.c1playernum);                                  /* no controlled player yet */
    ST_W(g.c2playernum);
    struct SortObj *puck = sortobj(puckscnum);
    g.fox = 0;                                            /* face off at center ice */
    g.foy = 0;
    uint16_t ass = pfaceoff;
    if (g.gmode2 & HI(0)) {                               /* shootout */
        ass = pshootout;
        g.BA_Skater_Offset = 8;
        g.BA_Goalie_SCnum = 0xB;
    }
    assreplace(ass, puck);
    g.sflags2 |= HI(sf2drec);                             /* don't record */
    g.sflags &= (uint16_t)~HI(sfwrap);                    /* reset the replay */
    g.lastsfx = 0xFFFF;
    g.recbpr = RAM_BASE;                                  /* the replay starts at M68K_RAM */
    g.OldVcount = g.Vcount;
    DoGameFrame();                                        /* two frames before the loop */
    g.palcount = 0xFFFF;
    DoGameFrame();
    g.CwdExciteLvl = (uint16_t)(g.gamelevel << 4);
    g.CurCrowdMeter = 0;
    g.HmTeam = g.HomeTeam;
    g.SongIndex = 0;
    ChooseSong();
    if (pccrowd_hook) pccrowd_hook(PCC_SONG, 0);   /* (an extension's in-game music timing) */
    song((int16_t)g.SongNum);                             /* the period start tune */
    if ((int16_t)g.gsp < 2) g.sflags3 |= 0x80;            /* periods 1 and 2 */
    Gameloop();
}

/* hockey94.asm:StartPer. Start a period: overtime flag, the faceoff animation, then with a fresh
 * stack: sound off, the rink, the clock, the opening faceoff, two frames, the crowd and the
 * period tune, and the game loop. */
void StartPer(void)
{
    if (g.gsp == 3) g.sflags7 |= 2;                       /* overtime */
    if (g.gsp == 3 && n4w_ot_fewer()) {                  /* (rules: NOSE4Web's overtime skaters, or the league's: both teams fewer) */
        team_struct(0)->tmap = n4w_ot_target(team_struct(0));
        team_struct(1)->tmap = n4w_ot_target(team_struct(1));
    }
    if (pccrowd_hook) pccrowd_hook(PCC_PERIOD, 0);                      /* (its StartPer) */
    ST_W(g.faceoffanim[0]);
    restart_at(start_period);                             /* movea.w #Stack,sp */
}

/* hockey94.asm:Gameloop. The game: a frame, the demo check, the pause when it is asked for. */
void Gameloop(void)
{
    for (;;) {
        DoGameFrame();
        demoread();
        if (g.sflags & HI(sfpz)) Pausemode();
    }
}

/* hockey94.asm:DoGameFrame. Wait for a vblank, then one frame of game logic: d7 (elapsed) =
 * the frames since the last pass. The clock and periodic events, the players, a delayed song,
 * the slot bit, the view, the replay recording, and the lists for the next vblank. */
void DoGameFrame(void)
{
    int16_t d7;
    while ((d7 = (int16_t)(g.Vcount - g.OldVcount)) == 0) hal_wait_vblank();
    g.OldVcount = g.Vcount;
    elapsed = d7;
    if (hat_hook) hat_hook(HAT_FRAME, d7);
    hold_tick();
    moves_frame();                                        /* (NHL 95's moves: 95G's CheckNewCarrier and shot timer, mods/moves/moves.c) */
    if (test_frame_hook) test_frame_hook();
    if (debug_frame_hook) debug_frame_hook();             /* (a host's debug codes: native/debugcodes.c) */
    periodicevents();
    updateplayers();
    if (stars_rule_on()) stars_tick();                   /* (rules: NHL 95 PC's three stars) */
    if (cup_rule_on()) cup_tick();                       /* (rules: NHL 95 PC's Stanley Cup presentation) */
    if ((int16_t)g.songdelay > 0 && --g.songdelay == 0) {
        stop_current_song(0);                             /* updateplayers' d0 is not followed (a register leak) */
        if (pccrowd_hook) pccrowd_hook(PCC_SONG, 3);   /* (an extension's in-game music timing) */
        song((int16_t)g.delayedsong);
    }
    setSlotBit();
    checkwindow();
    updatereplay();
    setvideo();
}

/* hockey94.asm:periodicevents. Called every game loop pass: penalties, the crowd, the arena
 * animation, the sound and the clock, then once a second the goalies, the excitement, the
 * late game song, the bench energy, injuries and the power play. */
void periodicevents(void)
{
    PenaltyManager();
    updatecrowdf();
    if (pccrowd_hook) pccrowd_hook(PCC_TICK, elapsed);                  /* (NHL 95 PC's crowd: DecayCrowdLevel, Crowd_Noise) */
    RunArenaAnim();
    updatesound();
    clockcont();
    if (g.sflags & HI(sfhor)) return;
    g.lldisp = (uint16_t)(g.lldisp - elapsed);
    if ((int16_t)g.lldisp >= 0) return;
    g.lldisp += 0x18;
    if (pccrowd_hook) pccrowd_hook(PCC_SECOND, 0);                      /* (its updatecrowdf) */
    ChkGoalies();
    UpdateCwdExcite();
    CheckLateGameSong();
    RestoreBenchEnergy();
    CheckInjury();
    updatepwrplay();
}

/* hockey94.asm:CheckInjury. Once a second: count InjCntDown down and show the injury box at
 * zero. */
void CheckInjury(void)
{
    g.InjCntDown--;
    if (g.InjCntDown != 0) return;
    if (RULE(RULE_SEASON)) { season_check_injury(); return; }   /* (SEASON=1: jmp SeasonShowInjury) */
    ShowInjuryBox();
}

/* hockey94.asm:RestoreBenchEnergy. Once a second: restore energy for the players on the
 * bench (line changes on). */
void RestoreBenchEnergy(void)
{
    if (g.OptLine != 0) return;
    for (int t = 0; t < 2; t++) {
        struct Team *tm = team_struct(t);
        for (int16_t d0 = 0x32; d0 >= 0; d0 -= 2) {
            if (tm->tmpdst[d0 / 2] != 0xFFFE) continue;
            uint16_t e = (uint16_t)(tm->tmpde[d0 / 2] + N4W(RULE_N4W_RECOVERY, 9));   /* (rules: NOSE4Web's bench rest) */
            if ((int16_t)e >= 0x1000) e = 0x1000;
            tm->tmpde[d0 / 2] = e;
        }
    }
}

/* hockey94.asm:CheckLateGameSong. Third period: choose and play a song once at the random
 * trigger time ResetClock set. */
void CheckLateGameSong(void)
{
    if (g.gsp != 2) return;
    if (g.gmode & (1 << gmhl)) return;
    if ((int16_t)g.gameclock > (int16_t)g.periodendtime) return;
    ST_W(g.periodendtime);                                /* fires once */
    g.HmTeam = g.HomeTeam;
    g.SongIndex = 5;
    ChooseSong();
    if (pccrowd_hook) pccrowd_hook(PCC_SONG, 5);   /* (an extension's in-game music timing) */
    song((int16_t)g.SongNum);
}

/* hockey94.asm:UpdateCwdExcite. Once a second: track the peak and running total of the crowd
 * excitement, then decay the level by 1. */
void UpdateCwdExcite(void)
{
    uint16_t d0 = g.CwdExciteLvl;
    if (d0 > g.MaxCwdExciteLvl) g.MaxCwdExciteLvl = d0;
    g.SumCwdExciteLvl += (uint32_t)(int32_t)(int16_t)d0;
    g.NumCwdExciteLvl++;
    g.CwdExciteLvl--;
    if ((int16_t)g.CwdExciteLvl < 0) g.CwdExciteLvl = 0;
}

/* hockey94.asm:updatecrowdf. Every game loop pass: the crowd level calms down and the crowd
 * animation frame is picked from it (cd0: frame / time pairs by level and step). */
void updatecrowdf(void)
{
    if ((int16_t)g.Crowdlevel >= 0x15E) g.Crowdlevel -= 3;   /* a loud crowd calms down faster */
    g.Crowdlevel = (uint16_t)(g.Crowdlevel - elapsed);
    if ((int16_t)g.Crowdlevel < 0) g.Crowdlevel = 0;
    g.Crowdcnt = (uint16_t)(g.Crowdcnt - elapsed);
    if ((int16_t)g.Crowdcnt < 0) {
        uint16_t d0 = g.Crowdlevel >> 1;
        if (d0 > 0x7F) d0 = 0x7F;
        d0 &= 0x60;
        g.Crowdstep = (uint16_t)((g.Crowdstep + 2) & 0x1E);
        d0 += g.Crowdstep;
        const uint8_t *tab = rom_ptr(SYM_cd0) + d0;
        g.Crowdframe = (uint16_t)((g.Crowdframe & 0xFF00) | tab[0]);
        uint16_t d1 = tab[1];
        uint16_t d2 = (uint16_t)(vdp_hv16() & d1);        /* random 0..time */
        g.Crowdcnt = (uint16_t)(d1 + d2);
    }
    g.Crowdframe &= 0xFF;
    if (g.Crowdlevel <= 0x118) return;
    uint16_t d0 = (uint16_t)(vdp_hv16() & 0x7F);        /* (move.w (HVcount).l: hal.h) */
    if ((int16_t)d0 < 0x13 || (int16_t)d0 > 0x19) return;
    g.Crowdframe = (uint16_t)((d0 << 8) | (g.Crowdframe & 0xFF));   /* a random extra frame when loud */
}

/* hockey94.asm:clockcont. Monitor the period clock: at zero stop everything and end the
 * period. */
void clockcont(void)
{
    if (g.gmode & (1 << gmclock)) return;
    if (g.gameclock != 0) return;
    g.disflags |= HI(dfclock);
    stop_current_song(0);                                /* periodicevents' d0 is not followed (a register leak) */
    if (sfx_hook) sfx_hook(SFX_HORN);                    /* (an extension's own horn in its place) */
    sfx(SYM_SFXhorn);
    freezewindow();
    clockcont_0();
}

/* hockey94.asm:clockcont_0. End of period. Periods 1-2 just end; at the end of the game the
 * winning team's skaters celebrate (the Stanley Cup after a series win) and the game over
 * penalty is added. */
void clockcont_0(void)
{
    struct SortObj *a3 = sortobj(puckscnum);
    assinsert(pnorm, a3);
    uint16_t pen;
    if ((int16_t)g.gsp < 2) {
        pen = 2;                                          /* PenEOP */
        AddPenalty2(pen, a3);
        return;
    }
    uint16_t d0 = ascore;
    a3 = sortobj(0);
    int cup = 0;
    if (g.gamelevel == 3) {
        if (g.bosgames == 7) cup = 1;
        else {                                            /* the Stanley Cup after 3 series wins */
            const struct Matchup *gs = &g.matchups[g.gamenum];
            int bottom = (gs->gsflags & MU_FLIPPED) != 0;  /* (the home team the tree's bottom team) */
            if ((int16_t)(g.teams[0].tmscore - g.teams[1].tmscore) < 0) bottom = !bottom;
            if ((bottom ? gs->gspobwins : gs->gspotwins) == 3) cup = 1;
        }
    }
    if (cup) {
        if (RULE(RULE_SEASON)) season_cup_won();          /* (SEASON=1 .sc: the season's champion) */
        d0 = astanley;
        for (int i = 0; i < 12; i++) sortobj(i)->pflags &= (uint8_t)~(1 << pfjoycon);
    }
    int16_t d1 = (int16_t)(g.teams[0].tmscore - g.teams[1].tmscore);
    if (d1 != 0) {
        if (d1 < 0) a3 = sortobj(6);                      /* the away team leads */
        if (cup && cup_rule_on()) { cup_begin(a3); a3 += 6; goto eog; }   /* (rules: NHL 95 PC's Stanley Cup presentation) */
        for (int i = 0; i < 6; i++, a3++) {
            if (a3->position <= 0) continue;              /* skip the goalie */
            assinsert(d0, a3);
            d0 = ascore;
        }
        goto eog;
    }
    if (g.gsp != 3 || g.OptPlayMode != 0 || (RULE(RULE_SEASON) && season_playoff_ot())) {   /* (SEASON=1: a season playoff game's overtime goes on until a goal) */
        AddPenalty2(2, a3);                               /* PenEOP */
        return;
    }
eog:
    ClearPenaltyBuffer();
    g.Crowdlevel += 0x3E8;
    if (pccrowd_hook) pccrowd_hook(PCC_GAMEEND, cup);
    g.gmode |= 1 << gmclock;
    g.gmode |= 0x40;
    ClearPenalties();
    AddPenalty2(4, a3);                                   /* PenEOG */
}

/* hockey94.asm:demoread. Monitor the pads in demo mode: start pauses, anything else ends the
 * demo. */
void demoread(void)
{
    if (g.cont1team != 0) return;
    if (g.cont2team != 0) return;
    uint16_t d0, d1, d2, d3;
    ReadJoy1(&d0, &d1, &d2, &d3);
    if (d1 & 0x80) { startpause1(); return; }
    if (EndDemoOnPress(d1)) return;
    ReadJoy2(&d0, &d1, &d2, &d3);
    if (d1 & 0x80) { startpause2(); return; }
    if (g.FourWayPlay == 0) { EndDemoOnPress(d1); return; }
    ReadJoy3(&d0, &d1, &d2, &d3);
    if (d1 & 0x80) { startpause3(); return; }
    if (EndDemoOnPress(d1)) return;
    ReadJoy4(&d0, &d1, &d2, &d3);
    if (d1 & 0x80) { startpause4(); return; }
    EndDemoOnPress(d1);
}

/* hockey94.asm:EndDemoOnPress. Any button on the pad just read ends the demo. Returns 1 when
 * it did. */
int EndDemoOnPress(uint16_t d1)
{
    if (d1 == 0) return 0;
    ExitToOpening();
    return 1;
}
/* startpause1. Demo end code 0, flag 1 cleared */
void startpause1(void) { g.pausepad = 0; g.sflags &= (uint16_t)~HI(sfpj); startpause(); }
/* startpause2. Demo end code 0, flag 1 set */
void startpause2(void) { g.pausepad = 0; g.sflags |= HI(sfpj); startpause(); }

/* hockey94.asm:startpause / startpause1-4. Pause at the end of this frame, remembering the
 * pad that asked. */
void startpause(void) { g.sflags |= HI(sfpz); }
/* startpause3. Demo end code 3, flag 1 cleared */
void startpause3(void) { g.pausepad = 3; g.sflags &= (uint16_t)~HI(sfpj); startpause(); }
/* startpause4. Demo end code 4, flag 1 set */
void startpause4(void) { g.pausepad = 4; g.sflags |= HI(sfpj); startpause(); }

/* hockey94.asm:Pausemode. The pause menu: fade out, silence, the menu for the pausing pad's team
 * (shootout or alternate item lists), run it until it is left, then put the rink back (vertical
 * or horizontal as it was), redraw the scores and fade in. */
void Pausemode(void)
{
    forceblack();
    uint16_t v = g.Vcount;
    while (g.Vcount == v) hal_wait_vblank();
    if (FIX(FIX_ORGAN)) organ_keep();                     /* (FIX_ORGAN: the organ's song carries on after the pause) */
    p_turnoff();
    uint16_t saved = g.sflags;
    struct Team *tm = seta2();
    uint32_t items = SYM_PauseText;
    if (g.gmode2 & HI(0)) items = SYM_PauseMenuItems;
    else if (tm->tmflags & 4) items = SYM_PauseText2;
    Pausemode_top(items, SYM_Pausemode_pall);
    for (;;) {
        MenuWaitVblank();
        uint16_t d0, d1, d2, d3;
        getpzjoy(&d0, &d1, &d2, &d3);
        struct Vid vid = { g.DMAList + (g.DMAlistend - ram_addr(g.DMAList)), g.Satt, 1 };                           /* a5 as setvideo left it */
        showclock(&vid);
        ProcessInputWithRepeat(&d1, d2, d3);
        if (HandleMenuInput(&d1)) break;
    }
    forceblack();
    g.sflags = saved;
    if (g.sflags & HI(sfhor)) {
        ReloadRefHorTiles();
        SetHor();
    } else {
        ClrHor();
    }
    vdp_ctrl16(SYM_VDPR_WINX);
    vdp_ctrl16(SYM_VDPR_WINY);
    view_rink_mode();                                     /* (the wide view's 40 columns again) */
    g.disflags |= HI(dfclock);
    g.sflags &= (uint16_t)~HI(sfpz);
    if (g.sflags & HI(sfhor)) g.Hscroll = (uint16_t)view_hor_shift();   /* (the wide view: the penalty screen's 256 in the middle again; SetHor, paused, left it at the left) */
    printscores1();
    setvideo();
    g.palcount = 0x18;
    while ((int16_t)g.palcount >= 0) hal_wait_vblank();
    if (FIX(FIX_ORGAN)) organ_back();
    g.OldVcount = g.Vcount;
}

/* hockey94.asm:Pausemode_pall. The draw routine of the pause menu: the window plane over
 * the horizontal rink, the crowd silenced, plane 3 erased. */
void Pausemode_pall(void)
{
    if (view_wide()) { vdp_ctrl16(SYM_VDPR_MODE4); vdp_ctrl16(SYM_VDPR_MODE3); }   /* (the wide view: the window plane is 32 columns, and the whole screen scrolls as one) */
    vdp_ctrl16(SYM_VDPR_WINX);
    vdp_ctrl16(SYM_VDPR_WINY + 0x1C);
    SetHor();
    setvideo();
    KillCrowd();
    printsmallz(str_Pausemode_pall_1, sizeof str_Pausemode_pall_1);
    eraser(0x20, 0x1C, 0x7FF);
}

/* hockey94.asm:seta2. The team struct of the pause joystick. */
struct Team *seta2(void)
{
    uint16_t t = (g.sflags & HI(sfpj)) ? g.cont2team : g.cont1team;
    return team_struct(t != 1);
}
