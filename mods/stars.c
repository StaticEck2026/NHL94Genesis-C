/* RULE_STARS 1: NHL 95 PC's three stars after the game, on the ice (src/engine/intro/FadeOutPalCycle.c in NHL95PC).
 *
 * The PC: Gameloop (1167B) runs PeriodOver after the last period (its PeriodOver_sp's GameOver only sets gameover), then
 * StartThreeStars (48F0B), then the post-game desk. Here the same place is the cartridge's PeriodOver_sp at the end of the game
 * (gsp 4): the stars first, then PeriodOver_sp again from their end (its end of period song, the Intermission screen with the
 * game's stats, GameOver). The cartridge's own stars box (ShowThreeStars, in the referee window after the final horn) is not drawn
 * then (src/setup.c).
 *
 *  - PickThreeStars (48AC8): the stars, by the PC's rules (below, stars_pick), from the cartridge's game stats.
 *  - StartThreeStars (48F0B): the twelve players parked off the ice (x -C8h, no assignment, out of play, not drawn), the puck parked
 *    at (C8h, -12Ch) on pucknothing, the referee (SortCords 10h) parked off the ice on assignment 15h (assthreestars, the sequence's
 *    controller), the penalties and signals cleared, two game frames, the camera at (-20h, 0) (its leftmost view: the bench side), the
 *    text overlay opened, then ThreeStarsLoop (48333) until seqtimer (2EE0h) runs out or the controller ends it; button 10h or 20h on
 *    either pad skips it (a fade). Then the crowd to 0 and the music reset.
 *  - assthreestars (495B8): waits while the overlay grows (its first 10h ticks) or shrinks (258h-267h). New: "EA Sports" on the
 *    overlay's top line, the third star first (temp1 2), a pause of 14h-27h ticks (+DCh with speech and music on), the star announced
 *    ("%s Star" with 1st / 2nd / 3rd, "<abbr>#<num> <first> <last>", PaPlayerNumber). When the pause runs out the star comes out:
 *    SortCords 5 (home) or 6 (away) becomes him (pnum, position 4 or 0 for a goalie, energy 300h, setplayer), the crowd to 5DCh
 *    (2BCh for the visitors), and his assignments: asseben (9: over the boards at the bench door), assstarskate (14h: a 4 point
 *    path), assleaveice (1Dh: back to the gate and over). Once he is off (temp1 64h, frame -1): a pause of 14h-31h ticks (+DCh) and
 *    the next star; after the first star the overlay closes (258h) and, at the pause's end, the sequence (seqtimer 0).
 *  - assstarskate (49460), SteerToTarget, MoveInDir: the path (assstarskate_path, one per side), a point reached within 30; a home
 *    skater after a home win may stop at a random point of it and celebrate (SPAcelebrate).
 *  - asseben (the PC's 9), assleaveice (4AB87): the PC's, with its rink's places put on the cartridge's (mods/pccoord.h).
 *  - UpdateTextOverlay (66E06): the overlay's timer (ovltimer): 0 to 10h it grows, 10h to 100h it runs on to its full showing, 258h to
 *    268h it shrinks, then -1 and the text lines cleared. DrawTextOverlay (665AD) is the host's (native/pcstars.c).
 *
 * The sequence's state is the game's RAM, so states, rollback and netplay keep it: the controller is the puck shadow (sort object 15,
 * the PC's referee in this part: off the ice, not drawn, position -1 so updateplayers leaves it alone), its temps the PC's (temp1 the
 * star, temp2 the pause, temp3 the star's object), and temp4 the overlay's timer, Xvel seqtimer, Yvel the star's assignment (0 asseben,
 * 1 assstarskate, 2 assleaveice, 3 off), Zvel the star on the overlay, the six rating bytes from weight the stars (team, slot), temp5
 * STARS_MAGIC while it runs (STARS_DONE from its end until PeriodOver_sp's second start). The star's object runs on anull and these assignments run from stars_tick,
 * after updateplayers (the PC's assignment code runs after its updateanim and movement too, so his speed is applied the next frame
 * either way). */
#include <stddef.h>
#include <string.h>
#include "game.h"
#include "rules.h"
#include "rosters.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "pccoord.h"
#include "view.h"

#define STARS_MAGIC 0x5354
#define STARS_DONE 0x5344
#define CTL (sortobj(15))
#define SEQTIMER 0x2EE0                                     /* (StartThreeStars) */
#define SPEECH_WAIT 0xDC                                    /* (assthreestars: + DCh with speech and music on, the PC's defaults) */
enum { PH_EBEN, PH_SKATE, PH_LEAVE, PH_OFF };

void (*stars_view_hook)(const struct stars_view *v);

#define NSTARS 3
/* (team, slot) x 3 (0xFF none) in the six rating bytes from weight: addressed from the object's start, so the compiler sees the room
 * the object has after weight and not the one byte of weight itself (gcc 16's -Wstringop-overflow) */
_Static_assert(offsetof(struct SortObj, weight) + 2 * NSTARS <= sizeof(struct SortObj), "the stars' bytes");
static uint8_t *stars(void) { return (uint8_t *)(void *)CTL + offsetof(struct SortObj, weight); }
int stars_on(void) { return g.gsp == 4 && CTL->temp5 == STARS_MAGIC && CTL->position == -1; }

/* ---- PickThreeStars (48AC8) ------------------------------------------------------------------------------------------------------ */

/* starskatermin / stargoaliemin by period length (gameopts.pertime: 5, 10, 20 minutes; the cartridge's 30 second periods as the
 * shortest) */
static const int8_t skatermin[3] = { 0x0A, 0x0F, 0x14 }, goaliemin[3] = { 0x0A, 0x14, 0x28 };
static int pertime(void) { return g.Optperlen < 3 ? g.Optperlen : 0; }

static int gwgteam, gwgplayer;
static int is_goalie(int t, int s) { return s < GetGoalieCount(team_struct(t)); }
/* the PC's skater stats words: 0 goals, 1 assists, 2 penalty minutes, 3 plus / minus (the cartridge keeps none: 0), 7 shots */
static int pst(int t, int s, int w)
{
    const struct Team *tm = team_struct(t);
    switch (w) { case 0: return tm->tmgoals[s]; case 1: return tm->tmassists[s]; case 2: return tm->ppim[s]; case 7: return tm->tmpshots[s]; }
    return 0;
}
/* the PC's goalie stats from hmglstats_w2: 0 shots against, 1 goals against (goalie k of the team; none past its goalies) */
static int gst(int t, int k, int w)
{
    if (k >= GetGoalieCount(team_struct(t))) return 0;
    const struct Team *tm = team_struct(t);
    return w ? tm->tmgoals[k] : tm->tmpshots[k];
}

static int add_star(int n, int t, int s)                   /* AddStar */
{
    if (n < 0 || n >= NSTARS) return 0;
    uint8_t *st = stars();
    for (int i = 0; i < n; i++) if (st[2 * i] == t && st[2 * i + 1] == s) return 0;
    st[2 * n] = (uint8_t)t; st[2 * n + 1] = (uint8_t)s;
    return 1;
}

static int star_eligible(int t, int s) { return (int16_t)team_struct(t)->tmpdst[s] < -1 ? 0 : 1; }   /* StarEligible: not on the bench */

/* the PC's rating record bytes the last tie break sums (1 speed, 2 agility, 4 shot power, 6 stick handling, 9 passing, 0Ah offensive
 * and 0Bh defensive awareness, 3 weight, 0Dh endurance, 5 checking: newskaterratingnames), each the cartridge's rating of that name */
static int rating_sum(int t, int s)
{
    const uint8_t *r = rosters_team(team_struct(t)->tmteam)->player[s].rating;
    return r[LR_SPEED] + r[LR_AGILITY] + r[LR_SHOT_POWER] + r[LR_STICK_HANDLING] + r[LR_PASS_ACCURACY] + r[LR_OFF_AWARENESS]
         + r[LR_WEIGHT] + r[LR_ENDURANCE] + r[LR_DEF_AWARENESS] + r[LR_CHECKING];
}

static int star_compare(int a, int b)                      /* StarCompare: a key is team * RS_ROSTER + slot */
{
    int ta = a / RS_ROSTER, pa = a % RS_ROSTER, tb = b / RS_ROSTER, pb = b % RS_ROSTER;
    int sa = pst(ta, pa, 1) + pst(ta, pa, 0), sb = pst(tb, pb, 1) + pst(tb, pb, 0);
    if (ta == gwgteam && pa == gwgplayer) sa += 2;
    if (tb == gwgteam && pb == gwgplayer) sb += 2;
    if (sa != sb) return sb - sa;
    if (pst(tb, pb, 0) != pst(ta, pa, 0)) return pst(tb, pb, 0) - pst(ta, pa, 0);
    if (sa > 0 && ta != tb) {
        int ds = (int16_t)team_struct(tb)->tmscore - (int16_t)team_struct(ta)->tmscore;
        if (ds != 0 && ((ds > 0) ^ tb)) return ds;
    }
    if (pst(tb, pb, 7) != pst(ta, pa, 7)) return pst(tb, pb, 7) - pst(ta, pa, 7);
    if (pst(tb, pb, 3) > 0 || pst(ta, pa, 3) > 0) return pst(tb, pb, 3) - pst(ta, pa, 3);
    sa = star_eligible(ta, pa);
    sb = star_eligible(tb, pb);
    if (sa != sb) return sb ? 1 : -1;
    return rating_sum(tb, pb) - rating_sum(ta, pa);
}

/* the cup decided by this game (clockcont_0's test, the PC's IsCupClinched) */
static int stars_cup_clinched(void)
{
    if (g.gamelevel != 3) return 0;
    if (g.bosgames == 7) return 1;
    const struct Matchup *gs = &g.matchups[g.gamenum];
    int bottom = (gs->gsflags & MU_FLIPPED) != 0;
    if ((int16_t)(g.teams[0].tmscore - g.teams[1].tmscore) < 0) bottom = !bottom;
    return (bottom ? gs->gspobwins : gs->gspotwins) == 3;
}

void stars_pick(void)
{
    uint8_t *st = stars();
    int n = 0;
    memset(st, 0xFF, 2 * NSTARS);
    gwgteam = gwgplayer = -1;
    int diff = (int16_t)(g.teams[1].tmscore - g.teams[0].tmscore);   /* (awscore - hmscore) */
    if ((g.sflags7 & 2) && diff != 0) {                      /* (overtime, curperiod > 3) */
        int i = diff > 0;
        if (i ^ (g.ltplayer < 6)) {                          /* (lasttouch: the winners touched it last) */
            gwgteam = i;
            gwgplayer = (uint8_t)team_struct(i)->tmtouch1;
            if (stars_cup_clinched()) n += add_star(n, i, gwgplayer);
        }
    }
    for (int i = 0; i < 2; i++) {
        if (team_struct(!i)->tmscore != 0) continue;         /* (a shutout) */
        int k = 0;
        if (gst(i, 1, 0) > gst(i, 0, 0)) k = 1;
        if (gst(i, 2, 0) > gst(i, 0, 0) && gst(i, 2, 0) > gst(i, 1, 0)) k = 2;
        if (gst(i, k, 0) > skatermin[pertime()]) n += add_star(n, i, k);
    }
    int list[2 * RS_ROSTER], m = 0;
    for (int t = 0; t < 2; t++)
        for (int s = 0; s < GetPlayerCount(team_struct(t)) && s < RS_ROSTER; s++) {
            if (is_goalie(t, s)) continue;
            list[m++] = t * RS_ROSTER + s;                   /* (the PC's roster status 5, in the lineup: the cartridge dresses its whole roster) */
        }
    for (int i = 1; i < m; i++) {                            /* (qsort's order, stable: every machine sorts ties the same) */
        int v = list[i], j = i;
        while (j > 0 && star_compare(list[j - 1], v) > 0) { list[j] = list[j - 1]; j--; }
        list[j] = v;
    }
    if (n >= 3) return;
    int i = 0;
    for (; i < m; i++) {
        int k = list[i];
        if (pst(k / RS_ROSTER, k % RS_ROSTER, 0) + pst(k / RS_ROSTER, k % RS_ROSTER, 1) > 1) {
            n += add_star(n, k / RS_ROSTER, k % RS_ROSTER);
            if (n >= 3) return;
        } else {
            for (int q = 0; q < 6; q++) {
                int t = q / 3, gk = q % 3, sh = gst(t, gk, 0);
                if (goaliemin[pertime()] <= sh && (gst(t, gk, 1) * 0x3E8 + sh / 2) / sh <= 0x4B) {
                    n += add_star(n, t, gk);
                    if (n >= 3) return;
                }
            }
            break;
        }
    }
    for (; i < m; i++) {
        int k = list[i];
        n += add_star(n, k / RS_ROSTER, k % RS_ROSTER);
        if (n >= 3) return;
    }
}

int stars_get(int i)
{
    const uint8_t *st = stars();
    return i < 0 || i >= NSTARS || st[2 * i] > 1 ? -1 : st[2 * i] << 8 | st[2 * i + 1];
}

/* ---- the star's assignments ------------------------------------------------------------------------------------------------------ */

/* MoveInDir: a goalie goalieacc; no direction: stop (9 while moving) or glide; else turn a step toward it and skate */
static void move_in_dir(struct SortObj *p, int dir)
{
    if (p->position == 0) { goalieacc((uint16_t)dir, p); return; }
    dir &= 0xF;
    if (dir > 7) {
        if (dir == 9 && (p->Xvel | p->Yvel)) { stopna(p); return; }
        if (!(p->pflags2 & (1 << pf2aip))) SetSPA(p, SPAglide);
        return;
    }
    int d = dir - p->facedir;
    if (d) p->facedir = (int16_t)(((((-d) & 4) >> 1) - 1 + p->facedir) & 7);
    SetSPA(p, SPAskate);
    playeracc(p->facedir, p);
}

/* SteerToTarget: every 12 frames (temp2's high byte) aim at x, y (less the speed's lead); there: 9, and standing, a step toward temp3 temp4 */
static void steer_to(struct SortObj *p, int16_t x, int16_t y)
{
    int8_t cnt = (int8_t)((uint16_t)p->temp2 >> 8), dir = (int8_t)p->temp2;
    if (--cnt < 0) {
        cnt += 12;
        int16_t dx = (int16_t)(x - (p->Xvel >> 8) - p->Xpos), dy = (int16_t)(y - (p->Yvel >> 8) - p->Ypos);
        dir = (dx <= 12 && dx >= -12 && dy <= 12 && dy >= -12) ? 9 : (int8_t)vtoa(dx, dy);
        if (dir > 7 && (p->Xvel | p->Yvel) == 0) {
            int d = p->facedir - vtoa((int16_t)(p->temp3 - p->Xpos), (int16_t)(p->temp4 - p->Ypos));
            if (d) p->facedir = (int16_t)((p->facedir + ((d & 4) >> 1) - 1) & 7);
        }
    }
    p->temp2 = (int16_t)((uint16_t)(uint8_t)cnt << 8 | (uint8_t)dir);
    move_in_dir(p, dir);
}

/* asseben (the PC's: at the bench door x -A0h, y (SCnum - 6, + 2 for the visitors) x 0Eh, over the boards; then facing 4, Xvel 1000h) */
static int eben(struct SortObj *p)
{
    if (p->pflags & (1 << pfalock)) return 0;
    if (p->pflags & (1 << pfna)) {
        p->pflags &= (uint8_t)~(1 << pfna);
        p->Xvel = p->Yvel = 0;
        p->Zvel = 0;
        int d = p->SCnum - 6;
        if (d >= 0) d += 2;
        p->Ypos = (int16_t)pc_y(d * 0xE); p->Yfrac = 0;
        p->Xpos = (int16_t)pc_x(-0xA0); p->Xfrac = 0;
        p->facedir = 2;
        p->pflags &= 0xCF;
        p->pflags |= 1 << pfalock;
        SetSPA(p, goalie_wall_spa(p, SPAwallright));       /* (the goalie's own hop with RULE_GOALIE, as asseben's) */
        return 0;
    }
    p->facedir = 4;
    p->pflags &= (uint8_t)~(1 << pfnc);
    p->pflags2 &= 0xDB;
    p->SPA = 0;
    p->Xvel = (int16_t)pc_speed(0x1000, g.PalMode);                 /* (the PC's speeds on the cartridge's frame: mods/pccoord.h) */
    return 1;
}

/* assstarskate_path: x, y of the four points, home then visitors (the PC's rink) */
static const int16_t path[2][4][2] = { { { -0x77, -0x37 }, { -0x36, -0x2D }, { -0x3B, 0x0F }, { -0x7C, 0x0A } },
                                       { { -0x5E, 0x14 }, { -0x2C, 0x05 }, { -0x40, -0x32 }, { -0x72, -0x14 } } };

static int starskate(struct SortObj *p)
{
    if (p->pflags & (1 << pfalock)) return 0;
    int side = (p->pflags & (1 << pfteam)) != 0;
    if (p->pflags & (1 << pfna)) {
        p->pflags &= (uint8_t)~(1 << pfna);
        p->temp5 = 0;
        p->temp2 = 8;
        p->temp1 = (int16_t)(p->position && !side && (int16_t)g.teams[0].tmscore > (int16_t)g.teams[1].tmscore ? randomd0(8) : -1);
        p->temp3 = (int16_t)pc_x(path[side][0][0]);
        p->temp4 = (int16_t)pc_y(path[side][0][1]);
    }
    int dx = p->Xpos - p->temp3, dy = p->Ypos - p->temp4;
    if (dx * dx + dy * dy < 0x384) {
        if (++p->temp5 > 3) return 1;
        p->temp3 = (int16_t)pc_x(path[side][p->temp5][0]);
        p->temp4 = (int16_t)pc_y(path[side][p->temp5][1]);
        if (p->temp1 == p->temp5) { p->pflags |= 1 << pfalock; SetSPA(p, SPAcelebrate); return 0; }
    }
    steer_to(p, p->temp3, p->temp4);
    return 0;
}

/* assleaveice: to the gate (-A8h, -1Ch home / 24h visitors), every 8 frames near it glide and turn to facing 4, then over (temp1 64h) */
static int leaveice(struct SortObj *p)
{
    if (p->pflags & (1 << pfalock)) return 0;
    if (p->temp1 == 100) { p->pflags2 &= 0xEF; p->frame = 0; return 1; }
    if (p->pflags & (1 << pfna)) {
        p->pflags &= (uint8_t)~(1 << pfna);
        p->pflags2 |= 4;
        p->temp2 = 8;
        p->temp4 = (int16_t)pc_y(!(p->pflags & (1 << pfteam)) ? -0x1C : 0x24);
        p->temp3 = (int16_t)pc_x(-0xA8);
        p->temp1 = 0;
        p->pflags2 |= 0x20;
        p->Wallcos = p->Wallsin = 0;
    }
    if (--p->temp1 < 0) {
        p->temp1 += 8;
        int d = p->Ypos - p->temp4, d0 = p->Xpos - p->temp3;
        if (d <= 0x14 && d >= -0x14 && d0 <= pc_dx(0x20)) {
            SetSPA(p, p->position == 0 ? SPAgready : SPAglide);
            p->pflags |= 1 << pfnc;
            if (p->facedir != 4) p->facedir = (int16_t)(((p->facedir < 4 ? 1 : -1) + p->facedir) & 7);
            p->Yvel = 0;
            p->Xvel = (int16_t)pc_speed(-0x800, g.PalMode);
            if (d0 > pc_dx(0x10)) return 0;
            p->Xvel = 0;
            if (p->facedir != 4) return 0;
            p->Xvel = (int16_t)pc_speed(-0x800, g.PalMode);
            p->facedir = 2;
            SetSPA(p, goalie_wall_spa(p, SPAwallleft));
            p->pflags |= 1 << pfalock;
            p->temp1 = 100;
            return 0;
        }
    }
    if (p->pflags & (1 << pfnc)) return 0;
    skateto(p->temp3, p->temp4, NULL, p);
    return 0;
}

/* ---- the sequence ----------------------------------------------------------------------------------------------------------------- */

static void view_out(void)
{
    if (!stars_view_hook) return;
    struct stars_view v = { 0 };
    if (stars_on()) {
        struct SortObj *c = CTL;
        v.on = 1;
        v.ovl = c->temp4;
        v.star = c->Zvel;
        if (v.star >= 0 && v.star < NSTARS && stars()[2 * v.star] <= 1) {
            const uint8_t *st = stars();
            const struct Team *tm = team_struct(st[2 * v.star]);
            const struct RosterTeam *T = rosters_team(tm->tmteam);
            const struct RosterPlayer *P = &T->player[st[2 * v.star + 1] % RS_ROSTER];
            v.number = (P->number >> 4) * 10 + (P->number & 15);
            int n = (int)(P->name.s[0] << 8 | P->name.s[1]) - 2;
            if (n < 0) n = 0;
            if (n > (int)sizeof v.name - 1) n = (int)sizeof v.name - 1;
            memcpy(v.name, P->name.s + 2, (size_t)n);
            v.name[n] = 0;
            n = (int)(T->abbr.s[0] << 8 | T->abbr.s[1]) - 2;
            if (n < 0) n = 0;
            if (n > (int)sizeof v.abbr - 1) n = (int)sizeof v.abbr - 1;
            memcpy(v.abbr, T->abbr.s + 2, (size_t)n);
            v.abbr[n] = 0;
        }
    }
    stars_view_hook(&v);
}

static void announce(struct SortObj *c)                       /* the overlay's lines and PaPlayerNumber */
{
    c->Zvel = c->temp1;
    if (c->temp1 < 0 || c->temp1 >= NSTARS) return;
    const uint8_t *st = stars();
    if (pa_hook && st[2 * c->temp1] <= 1) pa_hook(PA_STAR, team_struct(st[2 * c->temp1]), st[2 * c->temp1 + 1], c->temp1, 0);
}

static void finish(void)
{
    struct SortObj *c = CTL;
    c->position = 0;                                          /* (the shadow as setupice left it: defaultsprites_0) */
    c->temp5 = 0;
    assreplace(pshad, c);
    g.Crowdlevel = 0;                                         /* (CrowdFadeOut, Crowdlevel 0) */
    g.sflags &= (uint16_t)~HI(sfslock);
    c->temp5 = STARS_DONE;                                    /* (PeriodOver_sp's end of the game goes on: stars_begin lets it) */
    view_out();
    forceblack();
    PeriodOver_sp();
}

/* assthreestars, a frame of it; and the overlay's timer, UpdateTextOverlay's part for it */
static void controller(struct SortObj *c)
{
    if (c->temp4 >= 0) {
        if (c->temp4 < 0x100 || c->temp4 >= 0x258) c->temp4++;
        if (c->temp4 > 0x268) { c->temp4 = -1; c->Zvel = -1; }
    }
    if (c->temp4 != -1 && (c->temp4 < 0x10 || (c->temp4 >= 0x258 && c->temp4 < 0x268))) return;
    const uint8_t *st = stars();
    if (c->pflags & (1 << pfna)) {
        c->pflags &= (uint8_t)~(1 << pfna);
        c->temp1 = 2;
        c->temp2 = (int16_t)(randomd0(0x14) + 0x14 + SPEECH_WAIT);
        c->temp3 = -1;
        announce(c);
    }
    if (--c->temp2 > 0) return;
    if (c->temp1 < 0 || c->temp1 >= NSTARS) { c->Xvel = 0; return; }   /* (seqtimer 0, gameover: the end) */
    struct SortObj *q = c->temp3 >= 0 ? sortobj(c->temp3) : NULL;
    if (q && c->Yvel == PH_OFF) {
        c->temp2 = (int16_t)(randomd0(0x1E) + 0x14 + SPEECH_WAIT);
        c->temp3 = -1;
        if (--c->temp1 < 0) { c->temp4 = 0x258; return; }
        announce(c);
        return;
    }
    if (c->temp2 < 0) return;
    if (st[2 * c->temp1] > 1) { c->temp2 = 1; c->Yvel = PH_OFF; c->temp3 = 5; return; }   /* (no such star: the next, as when he is back) */
    int slot = (st[2 * c->temp1] != 0) + 5;
    c->temp3 = (int16_t)slot;
    q = sortobj(slot);
    int side = (q->pflags & (1 << pfteam)) != 0;
    g.Crowdlevel = side ? 0x2BC : 0x5DC;
    int pn = st[2 * c->temp1 + 1];
    struct Team *tm = team_struct(side);
    q->pnum = (uint8_t)pn;
    q->position = is_goalie(side, pn) ? 0 : 4;
    q->temp1 = 0;
    q->newpos = q->newpnum = 0xFF;
    tm->tmpde[pn] = 0x300;
    tm->tmpdst[pn] = 0xFFFE;                                  /* (setplayer's: he comes from the bench) */
    setplayer((uint16_t)pn, q);
    assreplace(anull, q);
    q->pflags |= 1 << pfna;
    c->Yvel = PH_EBEN;
}

static void star_frame(struct SortObj *c)
{
    if (c->temp3 < 0 || c->Yvel == PH_OFF) return;
    struct SortObj *q = sortobj(c->temp3);
    int done = c->Yvel == PH_EBEN ? eben(q) : c->Yvel == PH_SKATE ? starskate(q) : leaveice(q);
    if (done) {
        c->Yvel = (int16_t)(c->Yvel + 1);
        q->pflags |= 1 << pfna;
        if (c->Yvel == PH_OFF) { q->frame = 0; q->Xvel = q->Yvel = 0; }
    }
}

void stars_tick(void)
{
    if (!stars_on()) return;
    struct SortObj *c = CTL;
    star_frame(c);
    controller(c);
    c->Xvel = (int16_t)(c->Xvel - elapsed);
    if (c->Xvel < 0) c->Xvel = 0;
    view_out();
    if (c->Xvel == 0) { finish(); return; }
    uint16_t d0, d1, d2, d3;                                  /* (ThreeStarsLoop: button 10h or 20h on either pad skips it) */
    ReadJoy1(&d0, &d1, &d2, &d3);
    if (d1 & 0x30) { finish(); return; }
    ReadJoy2(&d0, &d1, &d2, &d3);
    if (d1 & 0x30) { finish(); return; }
}

/* StartThreeStars, after the stack reset (as start_period) */
static void stars_start(void)
{
    p_turnoff();
    setupice();
    stop_current_song(0);
    stars_pick();
    struct SortObj *c = CTL;
    g.RefCnt = 0xFFFF;                                        /* (RefPen, refsignal: no referee window) */
    g.RefPen = 0;
    g.gmode |= 1 << gmclock;
    g.gmode &= (uint8_t)~((1 << gmpen) | (1 << gmpendel));
    g.PenCntDwn = 0xFFFF;
    ClearPenaltyBuffer();
    g.InjCntDown = 0;
    ST_W(g.c1playernum);
    ST_W(g.c2playernum);
    g.PBnum = 0;
    for (int i = 0; i < 12; i++) {                            /* (the players parked off the ice, out of play) */
        struct SortObj *q = sortobj(i);
        q->temp3 = q->Xpos = (int16_t)pc_x(-0xC8); q->Xfrac = 0;
        q->temp4 = q->Ypos = 0; q->Yfrac = 0;
        q->temp5 = -100;
        q->Xvel = q->Yvel = 0;
        q->frame = 0;
        q->newpnum = q->newpos = 0xFF;
        SetSPA(q, 0);
        assreplace(anull, q);
        q->pflags &= 0xD7;
        q->pflags2 |= 4;
    }
    struct SortObj *pk = sortobj(puckscnum);                  /* (the puck parked on pucknothing) */
    pk->temp2 = 0x78;
    pk->Xpos = (int16_t)pc_x(0xC8); pk->Ypos = (int16_t)pc_y(-0x12C);
    pk->Xvel = pk->Yvel = 0;
    set_puck_carrier(0xFFFF);
    assreplace(pnothing, pk);
    c->position = -1;                                         /* (the controller: SortCords 10h, off the ice, not drawn) */
    c->frame = 0;
    c->Xvel = SEQTIMER;
    c->Yvel = PH_OFF;
    c->Zvel = -1;
    c->temp3 = -1;
    c->temp4 = 0;                                             /* (CloseTextOverlay: opened, growing) */
    c->temp5 = STARS_MAGIC;
    c->pflags |= 1 << pfna;
    g.glovecords = 0;                                         /* (the rink back from the intermission, as the face off's set up: ClrHor, */
    g.iflags = 0;                                             /* but no scoreboard: ThreeStarsLoop draws no HUD panel) */
    g.sflags2 &= (uint16_t)~HI(sf2refref);
    g.sflags |= HI(sfpz);
    ClrHor();
    g.sflags &= (uint16_t)~HI(sfpz);
    DoFill(0x800, g.maps[0].vram, 0x7FF);
    g.sflags |= HI(sfslock);                                  /* (the camera at (-20h, 0): the PC's leftmost view, the cartridge's) */
    g.xc1 = (uint16_t)-view_hpos();
    g.yc1 = 0;
    g.Hpos = g.xc1;
    g.Vpos = 0;
    g.OldVcount = g.Vcount;
    DoGameFrame();
    g.palcount = 0xFFFF;
    DoGameFrame();
    SprSort();
    g.palcount = 0x18;                                        /* (fadeinpending: ThreeStarsLoop's fade in, as the face off's) */
    Gameloop();
}

/* at the end of the game (PeriodOver_sp, gsp 4): with the rule, the three stars (does not return), then PeriodOver_sp again from
 * their end, which returns here once (the PC: Gameloop's StartThreeStars after the last PeriodOver, before the post-game desk) */
void stars_begin(void)
{
    if (!RULE(RULE_STARS) || !g.demoflag) return;
    if (CTL->temp5 == STARS_DONE) { CTL->temp5 = 0; return; }
    restart_at(stars_start);
}
