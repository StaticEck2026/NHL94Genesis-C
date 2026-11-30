/* RULE_CUP 1: NHL 95 PC's Stanley Cup presentation after the game that wins the cup (NHL95PC src: engine/control/findpc.c
 * clockcont_0, engine/logic/assboxenter.c, assbenchside.c, assstanley.c, assscore.c, engine/hud/checkwindow.c, data/engine/frames.asm).
 *
 * The cartridge: at the final horn of the game that wins the cup (its clockcont_0's test, the PC's IsCupClinched) the winning team's
 * first skater skates to the middle with the cup overhead (its own assstanley) and the others celebrate as after a goal. The PC, from
 * the same place (clockcont_0, 5D852), for a decided game: both controlled players and the puck carrier cleared, the puck (on 18h,
 * pucknorm) on 1Ah (pucknothing), all twelve off the pads, the box door set; for the cup: cupceremony 1, gmode bit 7 (the cup's
 * camera and the presenter drawn), the puck shadow (SortCords 15) on assignment 2Bh (assbenchside: the presenter), the winning skater
 * nearest the bench door spot (-91h, 6) on 2Ah (assboxenter) then 8 (assstanley), shotplayer -1, the others on 7 (assscore: in gmode
 * bit 7 to (-50h, 0)). Then the cartridge's end of the game as before (the penalty buffer, the crowd, the game over penalty).
 *
 *  - assboxenter (499D8): PenCntDwn held at 12Ch; to the spot (SkateToSpot), checked every 8 ticks: within 4 of it he stops there
 *    (SPAglide) and turns a step at a time to face the bench (6), then waits (temp1 100) for the presenter (his temp1 100). Then: the
 *    presenter's temp1 C8h, his flag 20h, SPAgvcup; the skater unflipped, picture 357, facing 2, energy full, SPAgetcup, and on to
 *    his next assignment (assstanley).
 *  - assbenchside (49BC2): as the puck shadow until the camera is at the bench (camx <= -20h, |camy| <= 14h); then at (-BEh, 3),
 *    picture 362h (866), SPAbrcup, stepping to -AFh from its third picture; at its end temp1 100. With temp1 200 (the cup given),
 *    standing (869) with no animation, 1 in 40 a tick SPAclap.
 *  - assstanley (4ABC5): SPAstansk and PenCntDwn 100h (the game ends when it runs out); at its end energy 300h and SPAstanley (the
 *    cartridge's own, the same frames and times); towards (-50h, 0), turning a step every 12 ticks.
 *  - checkwindow (65D01), gmode bit 7: the camera to (-100, 15) a step a tick: x stops at the PC's leftmost view (-20h), y within
 *    5 of 15.
 *  - DrawRinkObjects (61862): the presenter (his pictures 866-871, no cartridge art) drawn with the rink's objects, under every
 *    sprite (the host's: native/pcspr.c).
 *
 * The PC's rink places are put on the cartridge's (mods/pccoord.h); its ticks are the cartridge's frames (by elapsed), as everywhere
 * in mods/; its energy is half the cartridge's (800h full, the cartridge's 1000h). The state is the game's RAM: the presenter's
 * temp5 CUP_MAGIC while it runs (from clockcont_0 to PeriodOver_sp), temp2 the skater given the cup, temp1 the PC's temp1, temp3
 * the PC picture he shows this frame and temp4 the one updateanim shows next (his frame is CUP_PRES_FRAME, mods/anims.h). The
 * skater runs on anull through his assboxenter (cup_tick, after updateplayers, as the PC's after its movement) and then on the
 * cartridge's astanley slot, which with the rule is the PC's assstanley (cup_stanley). */
#include "game.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "anims.h"
#include "pccoord.h"
#include "view.h"

#define CUP_MAGIC 0x4355
#define PRES (sortobj(15))

int cup_on(void) { return rules[RULE_CUP] && g.demoflag && PRES->temp5 == CUP_MAGIC && !(g.gmode & (1 << gmhl)); }

/* clockcont_0's decided game with the cup (the cartridge's own branch has taken the twelve off the pads); a3 the winning team's
 * first object */
void cup_begin(struct SortObj *a3)
{
    g.c1playernum = g.c2playernum = 0xFFFF;                   /* c1playernum, c2playernum, puckc -1 */
    set_puck_carrier(0xFFFF);
    struct SortObj *pk = sortobj(puckscnum);
    if (pk->asslist[pk->assnum] == pnorm) assreplace(pnothing, pk);
    struct SortObj *pr = PRES;                                /* cupceremony, gmode bit 7 */
    assinsert(anull, pr);
    pr->temp5 = CUP_MAGIC;
    int32_t dmin = 40000;                                     /* the skater nearest (-91h, 6), in the PC's places */
    int16_t best = a3->SCnum;
    for (int i = 0; i < 6; i++) {
        const struct SortObj *p = a3 + i;
        if (p->position <= 0 || (p->pflags2 & 4)) continue;   /* (the cartridge keeps a boxed skater on the ice, unavailable: the PC's is off it) */
        int32_t dx = cart_pc_x(p->Xpos) + 0x91, dy = cart_pc_y(p->Ypos) - 6;
        int32_t d = dx * dx + dy * dy;
        if (d <= dmin) { dmin = d; best = p->SCnum; }
    }
    pr->temp2 = best;
    g.shotplayer = 0xFFFF;
    for (int i = 0; i < 6; i++) {
        struct SortObj *p = a3 + i;
        if (p->position <= 0) continue;
        if (p->SCnum == best) {
            assinsert(astanley, p);
            assinsert(anull, p);                              /* (assboxenter: cup_tick) */
        } else {
            assinsert(ascore, p);
        }
    }
}

/* PeriodOver_sp: the game is over, the presentation with it */
void cup_end(void)
{
    if (PRES->temp5 == CUP_MAGIC) PRES->temp5 = 0;
}

/* assscore's spot in gmode bit 7 */
/* RULE_CELEBRATE: NHL 95 PC's assscore (src/engine/logic/assscore.c) starts by taking the puck off a celebrating skater, puckc -1 and
 * a puck on 18h (pnorm) to 1Ah (pnothing): he leaves it where it is. The cartridge's keeps it on him, and in a shot's wind up when the
 * celebration cuts it off he cannot skate (ShotMode waits for C) */
void celebrate_drop(struct SortObj *o)
{
    if ((int16_t)puck_carrier() != o->SCnum) return;
    set_puck_carrier(0xFFFF);
    struct SortObj *pk = sortobj(puckscnum);
    if (pk->asslist[pk->assnum] == pnorm) assreplace(pnothing, pk);
}

void cup_score_spot(struct SortObj *o)
{
    o->temp3 = (int16_t)pc_x(-0x50);
    o->temp4 = (int16_t)pc_y(0);
}

static int16_t absw(int16_t v) { return v < 0 ? (int16_t)-v : v; }

/* the first frame of a mod animation (direction 0) */
static uint16_t spa_first(uint16_t spa)
{
    const uint8_t *t = mod_spa_table(spa);
    unsigned off = (unsigned)(t[0] << 8 | t[1]);
    return (uint16_t)(t[off] << 8 | t[off + 1]);
}


/* checkwindow in gmode bit 7. Returns 1 when it moved the camera (the cartridge's is not run) */
int cup_camera(void)
{
    if (!cup_on()) return 0;
    g.xc1 = (uint16_t)pc_x(-100);
    g.yc1 = (uint16_t)pc_y(0xF);
    int16_t ym = (int16_t)pc_dy(5), vp = (int16_t)g.Vpos, d0 = (int16_t)((int16_t)g.yc1 - vp), d1 = 0;
    if (d0 < -ym) d1 = (int16_t)pc_y(0x14);
    else if (d0 > ym) d1 = (int16_t)pc_y(0xA);
    if (absw(d0) > ym && d1 != vp) g.Vpos = (uint16_t)(vp + (d1 > vp ? 1 : -1));   /* (a step a tick: the gap, at most 20h, >> 5, at least 1) */
    int16_t left = (int16_t)-view_hpos(), hp = (int16_t)g.Hpos;   /* (x: to -20h, the PC's leftmost view: the cartridge's) */
    if (hp != left) g.Hpos = (uint16_t)(hp + (left > hp ? 1 : -1));
    return 1;
}

static int16_t sgn_pc(int16_t v, int c) { return (int16_t)(v < 0 ? -c : c); }

/* SkateToSpot (4E292), a skater's, with no evade routine: to (x, y) through skateto; within 8 both ways put on it at rest; near an end's
 * goal line or along the end boards aimed round (the PC's places on the cartridge's rink); within 19h speeds over 9C4h cut a quarter;
 * a far axis under 640h gets 640h toward the spot (SPAglide, or SPAskate from a still glide); facedir a step toward it unless within a
 * step or temp2's high byte is set */
static void skate_to_spot(struct SortObj *p, int16_t x, int16_t y)
{
    int pal = g.PalMode != 0;
    int16_t dx = (int16_t)(x - p->Xpos), adx = absw(dx), dy = (int16_t)(y - p->Ypos), ady = absw(dy);
    if (adx < pc_dx(8) && ady < pc_dy(8)) {
        p->Yvel = 0;
        p->Xvel = 0;
        p->Xpos = x;
        p->Ypos = y;
        return;
    }
    int16_t axp = absw(p->Xpos), ayp = absw(p->Ypos), ary = absw(y);
    if (axp <= pc_dx(0x1E) && ayp >= pc_y(0xF2) && ary < pc_y(0xF2)) {
        y = sgn_pc(p->Ypos, pc_y(0xFC));
        x = sgn_pc(x, pc_x(0x28));
        if ((p->Yvel > 0) ^ (p->Ypos > 0)) p->Yvel = 0;
        dx = (int16_t)(x - p->Xpos); adx = absw(dx); dy = (int16_t)(y - p->Ypos); ady = absw(dy);
    } else if (axp >= pc_x(0x10) && axp <= pc_x(0x1E) && ayp >= pc_y(0xE8) && (int16_t)(p->Ypos ^ y) >= 0 && ary < pc_y(0xE8)
               && ary > pc_y(0xE0) && absw(x) < pc_x(0x14)) {
        y = sgn_pc(p->Ypos, pc_y(0xDC));
        x = sgn_pc(p->Xpos, pc_x(0x28));
        if ((p->Xvel > 0) ^ (p->Xpos > 0)) p->Xvel = 0;
        dx = (int16_t)(x - p->Xpos); adx = absw(dx); dy = (int16_t)(y - p->Ypos); ady = absw(dy);
    }
    skateto(x, y, NULL, p);
    int16_t cut = (int16_t)pc_speed(0x9C4, pal), go = (int16_t)pc_speed(0x640, pal);
    if (adx < pc_dx(0x19) && ady < pc_dy(0x19)) {
        if (absw(p->Xvel) > cut) p->Xvel = (int16_t)(p->Xvel - p->Xvel / 4);
        if (absw(p->Yvel) > cut) p->Yvel = (int16_t)(p->Yvel - p->Yvel / 4);
    }
    if (adx >= pc_dx(8) && absw(p->Xvel) < go) {
        if (p->Xvel == 0 && p->SPA == SPAglide) SetSPA(p, SPAskate);
        else if (p->SPA == 0) SetSPA(p, SPAglide);
        p->Xvel = dx > 0 ? go : (int16_t)-go;
    }
    if (ady >= pc_dy(8) && absw(p->Yvel) < go) {
        if (p->Xvel == 0 && p->SPA == SPAglide) SetSPA(p, SPAskate);
        else if (p->SPA == 0) SetSPA(p, SPAglide);
        p->Yvel = dy > 0 ? go : (int16_t)-go;
    }
    int d = (int)((vtoa((int16_t)(x - p->Xpos), (int16_t)(y - p->Ypos)) - p->facedir) & 7);
    if (((d + 1) & 7) > 2 && !((uint16_t)p->temp2 >> 8)) p->facedir = (int16_t)(((d < 5 ? 1 : -1) + p->facedir) & 7);
}

/* assboxenter */
static void boxenter(struct SortObj *p)
{
    struct SortObj *pr = PRES;
    g.PenCntDwn = 0x12C;
    if (p->pflags & (1 << pfalock)) return;
    if (p->pflags & (1 << pfna)) {
        p->pflags &= (uint8_t)~(1 << pfna);
        p->temp2 = 8;
        p->temp4 = (int16_t)pc_y(6);
        p->temp3 = (int16_t)pc_x(-0x91);
        p->temp1 = 0;
        p->temp5 = 0;
    }
    if (p->temp1 == 100) {
        if (p->temp1 != pr->temp1) return;                    /* (the presenter not there yet) */
        pr->temp1 = 0xC8;
        pr->pflags3 = 0;
        pr->pflags |= 1 << pfalock;
        SetSPA(pr, MA_SPA(MA_GVCUP));
        p->attribute &= (uint16_t)~HI(3);
        p->frame = spa_first(MA_SPA(MA_GETCUP));
        p->facedir = 2;
        p->glitch = 0;
        p->pflags |= 1 << pfalock;
        SetSPA(p, MA_SPA(MA_GETCUP));
        loadTeamStruct(p, NULL)->tmpde[(int8_t)p->pnum] = 0x1000;   /* (the PC's 800h: full) */
        assexit(p);
        return;
    }
    p->temp1 = (int16_t)(p->temp1 - elapsed);
    if (p->temp1 < 0) {
        p->temp1 = (int16_t)(p->temp1 + 8);
        int16_t dy = (int16_t)(p->Ypos - p->temp4), dx = (int16_t)(p->Xpos - p->temp3);
        if (absw(dy) <= pc_dy(4) && dx <= pc_dx(4)) {
            p->Ypos = p->temp4;
            p->Xpos = p->temp3;
            p->Yvel = 0;
            p->Xvel = 0;
            SetSPA(p, SPAglide);
            p->pflags |= 1 << pfnc;
            if (p->facedir != 6) p->facedir = (int16_t)(((p->facedir < 7 && p->facedir > 2 ? 1 : -1) + p->facedir) & 7);
            if (p->facedir == 6) p->temp1 = 100;
            return;
        }
    }
    if (p->pflags & (1 << pfnc)) return;
    skate_to_spot(p, p->temp3, p->temp4);
}

/* assbenchside */
static void benchside(struct SortObj *pr)
{
    if (pr->pflags & (1 << pfna)) {
        puckshadow(NULL, pr);
        if ((int16_t)g.Hpos > (int16_t)-view_hpos()) return;  /* (camx > -20h: the PC's leftmost view, the cartridge's) */
        if (absw((int16_t)g.Vpos) > pc_dy(0x14)) return;
        pr->pflags &= (uint8_t)~(1 << pfna);
        pr->Xpos = (int16_t)pc_x(-0xBE);
        pr->Ypos = (int16_t)pc_y(3);
        pr->temp1 = 0;
        pr->Xvel = pr->Yvel = 0;
        pr->glitch = 0;
        pr->frame = CUP_PRES_FRAME;
        pr->temp3 = pr->temp4 = 866;
        SetSPA(pr, MA_SPA(MA_BRCUP));
    }
    if (pr->temp1 < 100) {
        if (!pr->SPA) { pr->temp1 = 100; return; }
        if (pr->SPAnum >= 8 && (int16_t)pr->SPAcnt <= 0xB) pr->Xpos = (int16_t)pc_x(-0xAF);   /* (the PC's SPAnum 4: its third picture) */
        return;
    }
    if (pr->temp1 == 200 && pr->temp3 == 869 && !pr->SPA && !randomd0(0x28)) SetSPA(pr, MA_SPA(MA_CLAP));
}

/* assstanley (the cartridge's astanley slot with the rule) */
void cup_stanley(struct Team *tm, struct SortObj *o)
{
    if (o->pflags & (1 << pfalock)) return;
    if (o->pflags & (1 << pfna)) {
        o->pflags &= (uint8_t)~(1 << pfna);
        o->temp3 = (int16_t)pc_x(-0x50);
        o->temp4 = (int16_t)pc_y(0);
        o->temp1 = 0;
        o->glitch = 0;
        SetSPA(o, MA_SPA(MA_STANSK));
        g.PenCntDwn = 0x100;
    }
    if (!o->SPA) {
        loadTeamStruct(o, NULL)->tmpde[(int8_t)o->pnum] = 0x600;   /* (the PC's 300h) */
        SetSPA(o, SPAstanley);
    }
    uint16_t d0 = vtoa((int16_t)(o->temp3 - o->Xpos), (int16_t)(o->temp4 - o->Ypos));
    if ((int16_t)d0 > 7) return;
    o->temp1 = (int16_t)(o->temp1 - elapsed);
    if (o->temp1 < 0) {
        o->temp1 = (int16_t)(o->temp1 + 12);
        if (o->facedir != (int16_t)d0) o->facedir = (int16_t)((o->facedir + 1) & 7);
    }
    playeracc((int16_t)d0, o);
}

/* each game frame after updateplayers: the skater's assboxenter, the presenter's assbenchside, and the presenter's picture */
void cup_tick(void)
{
    if (!cup_on()) return;
    struct SortObj *pr = PRES;
    if (pr->frame == CUP_PRES_FRAME) pr->temp3 = pr->temp4;  /* (the picture updateanim showed this frame) */
    struct SortObj *p = sortobj((uint16_t)pr->temp2);
    if (p->asslist[p->assnum] == anull) boxenter(p);
    if (pr->asslist[pr->assnum] == anull) benchside(pr);
    if (pr->frame == CUP_PRES_FRAME && pr->SPA) {             /* (the one it shows next: updateanim reads its entry before it steps) */
        int f = ma_cup_pc(pr->SPA, pr->SPAnum);
        if (f >= 0) pr->temp4 = (int16_t)f;
    }
}

/* the presenter's NHL 95 PC picture now (-1: none) */
int cup_presenter_pc(void)
{
    const struct SortObj *pr = PRES;
    return cup_on() && pr->frame == CUP_PRES_FRAME && !(pr->pflags & (1 << pfna)) ? pr->temp3 : -1;
}
