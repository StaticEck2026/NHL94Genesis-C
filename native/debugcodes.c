/* The Game page's debug aids (Abdul 2026-11-30), offline only: codes typed on the keyboard during a game, each one shot (it
 * clears once it has happened), and short period lengths: the setup menu's Per. Length gets 30 Seconds and 5 Seconds (Abdul
 * 2026-11-30: the row only unlocks them; the length is picked there).
 *
 *   HOMEGOAL / AWAYGOAL   the puck put into the net that team attacks: a goal for it
 *   PSHOT                 a skater on a breakaway hooked: a penalty shot (PenShotChk), for a team at random
 *   PENALTY               a minor (charging ... holding) on a skater of a team at random (AddPenalty2: called even with penalties off)
 *   INJURY                a skater of a team at random hurt, as a check that injures does it (collide.c's carrier fall:
 *                         setInjuryType, the injury box after 4 seconds; play stopped without a penalty)
 *   FIGHT                 the next check a fight (frontend.c's, mods/fight/fight.c's checkfight)
 *
 * The codes act at a frame of the game in play (debug_frame_hook, src/hockey.c's DoGameFrame), the period length at ResetClock
 * (period_time_hook). A host-side flag is not pad input, so in a session or online play neither does anything. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "game.h"
#include "anim_gen.h"
#include "debugcodes.h"

static SDL_atomic_t armed;                                /* (the codes typed, not yet happened: 1 << DC_...) */
static SDL_atomic_t per_len;                              /* (the debug period lengths on the setup menu: 1 on) */
static int (*offline_fn)(void);

void debugcodes_arm(int code) { SDL_AtomicSet(&armed, SDL_AtomicGet(&armed) | 1 << code); }
void debugcodes_period(int v) { SDL_AtomicSet(&per_len, v); }

static int skater(int t, int not_out, struct SortObj **out)   /* (a skater of team t at random: not the goalie, not off the ice) */
{
    struct SortObj *list[8];
    int n = 0;
    struct SortObj *s = sortobj_at(team_struct(t)->tmsort);
    for (int k = 0; k < 6; k++)
        if (s[k].position > 0 && !(not_out && (s[k].pflags2 & 4))) list[n++] = &s[k];
    if (!n) return 0;
    *out = list[randomd0((uint16_t)n)];
    return 1;
}

static int take(int code)                                 /* (code typed: cleared, 1) */
{
    for (;;) {
        int v = SDL_AtomicGet(&armed);
        if (!(v & 1 << code)) return 0;
        if (SDL_AtomicCAS(&armed, v, v & ~(1 << code))) return 1;
    }
}

/* NHL94_DEBUG_CODES="CODE:FRAME ..." (a test aid, headless): each code armed at that frame of the game (g.Vcount), as if typed */
static void test_codes(void)
{
    static const char *spec;
    static int read;
    if (!read) { read = 1; spec = getenv("NHL94_DEBUG_CODES"); }
    static const char *const names[] = { "homegoal", "awaygoal", "pshot", "penalty", "injury" };
    while (spec && *spec) {
        char name[16]; int at, n = 0;
        if (sscanf(spec, "%15[a-z]:%d%n", name, &at, &n) != 2) { spec = NULL; break; }
        if ((int)g.Vcount < at) break;
        for (int i = 0; i < 5; i++) if (!strcmp(name, names[i])) debugcodes_arm(i);
        spec += n;
        while (*spec == ' ' || *spec == ',') spec++;
    }
}

static void debug_frame(void)
{
    if (!g.demoflag || (offline_fn && !offline_fn())) return;
    test_codes();
    int clock = !(g.gmode & (1 << gmclock)), play = g.gmode == 0;
    for (int home = 0; home < 2 && clock; home++) {
        if (!(SDL_AtomicGet(&armed) & 1 << (home ? DC_HOMEGOAL : DC_AWAYGOAL)) || !take(home ? DC_HOMEGOAL : DC_AWAYGOAL)) continue;
        struct SortObj *o = sortobj(puckscnum);           /* (as HOLDTEST's goal: the home team shoots up the rink, the ends swapped by gmdir) */
        int dir = (home ? 1 : -1) * ((g.gmode & (1 << gmdir)) ? -1 : 1);
        o->Xpos = o->OldXpos = 0; o->Ypos = (int16_t)(dir * 0x108); o->OldYpos = (int16_t)(dir * 0x100);
        o->Zpos = o->OldZpos = 2; o->Yvel = (int16_t)(dir * 0x300); o->Xvel = 0; o->Zvel = 0;
        fprintf(stderr, "debug: a goal for the %s team\n", home ? "home" : "away");
        return;
    }
    if (!play) return;
    struct SortObj *a, *b;
    int t = randomd0(2);
    if ((SDL_AtomicGet(&armed) & 1 << DC_PSHOT) && skater(1 - t, 1, &a) && skater(t, 1, &b) && take(DC_PSHOT)) {
        b->pflags3 |= 1 << pf3break;                      /* (b on a breakaway, a hooks him: HOLDTEST's ps) */
        if (!g.OptPen) g.OptPen = 1;
        AddPenalty(PenShotChk(0x1E, b, a), a);
        fprintf(stderr, "debug: a penalty shot for team %d\n", t);
        return;
    }
    if ((SDL_AtomicGet(&armed) & 1 << DC_PENALTY) && skater(t, 1, &a) && take(DC_PENALTY)) {
        static const uint16_t minors[] = { 0x16, 0x18, 0x1A, 0x1C, 0x1E, 0x20, 0x22, 0x24 };   /* (Penaltylist's: charging ... holding) */
        uint16_t pen = minors[randomd0(sizeof minors / sizeof minors[0])];
        AddPenalty2(pen, a);
        fprintf(stderr, "debug: penalty %X on team %d\n", pen, t);
        return;
    }
    if ((SDL_AtomicGet(&armed) & 1 << DC_INJURY) && skater(t, 1, &a) && skater(1 - t, 1, &b) && take(DC_INJURY)) {
        if ((int16_t)puck_carrier() == (int16_t)a->SCnum) puck_loose();
        SetSPA(a, SPAinjuryfall);                         /* (collide.c's carrier fall, with no penalty) */
        setInjuryType(a, b, 1);
        fight_game_injury(a);                             /* (with fighting: out for the game, he bleeds) */
        if (!(g.sflags7 & (1 << 5))) SetSPA(a, SPAinjury1);
        g.InjCntDown = 4;
        AddPenalty2(0x14, b);
        fprintf(stderr, "debug: an injury on team %d\n", t);
    }
}

static uint16_t period_time(void)                       /* (Per. Length 4: 5 seconds; the cartridge's table ends at 3, its 30 Seconds) */
{
    return g.Optperlen == 4 ? 5 : 0;
}

static int perlen_extra(void)                            /* (30 Seconds and 5 Seconds on the setup menu: offline, the row on) */
{
    return SDL_AtomicGet(&per_len) && !(offline_fn && !offline_fn()) ? 2 : 0;
}

void debugcodes_init(int (*offline)(void))
{
    offline_fn = offline;
    debug_frame_hook = debug_frame;
    period_time_hook = period_time;
    perlen_extra_hook = perlen_extra;
}
