/* NHL 95 PC's passing in the 94 game (RULE_PASSING 1, src/rules.h); 0 is the cartridge's (native/vanilla/mods.c has its answers).
 *
 * Traced from NHL95PC src/engine/pass/pass.asm (dopass 54DF4, passtoa0 551CF, chk4pass 55493, ScatterPass, PassLaneChk 54C09),
 * input/input.asm (asspassrec 50F3F, PassCompleted), skate/EvadePlayers.c (skatetopuck) and dopass.c (wallcoll 587D3's
 * passplayer). The PC's ratings are half the cartridge's (its passacc and spodds 0-15, the cartridge's 0-1Eh: AttributeCalc's
 * rating * 5), so its formulas take the cartridge's halved, as mods/moves.c does. Places and distances the PC measures on its own
 * rink (chk4pass, skatetopuck) are measured there here too (mods/pccoord.h), with the PC's numbers.
 *
 * What stays the cartridge's (deliberately): the receiver choice in dopass (the PC's is the same test: within one step of passdir,
 * 10000h unless straight, the nearest), measured on the cartridge's rink; the one-timer pass (A, sflags5 bit 3); the square root
 * (Sroot for the PC's IntSqrt: only the clamp of a negative root to 0 is the PC's); avdgoal (the cartridge's nets); the sounds (the
 * PC's 98h and 99h are samples of its own sound bank: here the cartridge's flat pass sound and its stick deflection, which is what
 * the PC's 99h is elsewhere, doshot's miss and a stick deflection).
 *
 * No state beyond the game's own RAM: chk4pass's drop pass target (the PC's passlane byte and word 48h) lives only for the dopass
 * chk4pass makes, as the PC's can be read only there (chk4pass clears it first, and a pad player's dopass does not read it). */
#include "pccoord.h"
#include "game.h"
#include "rules.h"
#include "symbols_gen.h"
#include <stdlib.h>

#define PFLAG(o, b) ((o)->pflags & (1 << (b)))
#define HIB(w) ((int8_t)((uint16_t)(w) >> 8))
#define SET_HIB(f, b) ((f) = (int16_t)(((uint16_t)(uint8_t)(b) << 8) | ((uint16_t)(f) & 0xFF)))

static int16_t puckx(void) { return (int16_t)g.puckx[0]; }
static int16_t pucky(void) { return (int16_t)g.pucky; }
static int16_t puckvx(void) { return (int16_t)g.puckvx; }
static int16_t puckvy(void) { return (int16_t)g.puckvy; }
static int16_t puckc(void) { return (int16_t)puck_carrier(); }
static int dist(int dx, int dy) { return Sroot((uint32_t)(dx * dx + dy * dy)); }   /* (the PC's vecdist) */
#define PX(o) cart_pc_x((o)->Xpos)
#define PY(o) cart_pc_y((o)->Ypos)
static int ppx(void) { return cart_pc_x(puckx()); }
static int ppy(void) { return cart_pc_y(pucky()); }
static int on(void) { return RULE(RULE_PASSING) == 1; }

static struct SortObj *lane_to;                          /* chk4pass's drop pass target for its dopass (the PC's passlane, word 48h) */

/* ---- dopass (54DF4) ---- */

/* the pass speed: A0h + 4 * passacc (the PC's 0-15; 8 for a goalie), not the cartridge's A0h + 2 * passacc and its odd ratings'
 * sixteenth more */
int pass_speed(const struct SortObj *o)
{
    if (!on()) return 0;
    int w = o->position == 0 ? 8 : o->passacc >> 1;
    g.passspeed = (uint16_t)((w << 2) + 0xA0);
    return 1;
}

/* a computer passer chk4pass gave a drop pass target (passlane): ScatterPass to him, and dopass ends there (no swing, no sound) */
int pass_cpu_scatter(struct SortObj *o)
{
    if (!on() || PFLAG(o, pfjoycon) || !lane_to) return 0;
    struct SortObj *to = lane_to;
    lane_to = NULL;
    moves_scatter_pass(o, to);
    return 1;
}

/* the goalie's pass: his swing locks him (pflags2 bit 1); a pad's goalie gives the pad to the receiver when there is one the pads do
 * not have (restorepl for the pad that has him), else to the pad's nearest skater (changeplayer). 1: done (the PC's), 0: the rule off */
int pass_goalie(struct SortObj *o, struct SortObj *to)
{
    if (!on()) return 0;
    o->pflags2 |= 1 << pf2aip;
    if (!PFLAG(o, pfjoycon)) return 1;
    if (to && !PFLAG(to, pfjoycon)) {
        to->pflags3 |= 0x40;                               /* (the cartridge's: the new player lets go of B first, its pass is on B let go) */
        if ((uint16_t)o->SCnum == g.c1playernum) setc1player((uint16_t)to->SCnum);
        else setc2player((uint16_t)to->SCnum);
    } else
        changeplayer((uint16_t)((uint16_t)o->SCnum == g.c1playernum ? 0 : 2), o);
    return 1;
}

/* the pass sound: the PC's 99h for a high pass (the puck's hop 6 or more), else 98h */
int16_t pass_sound(int16_t snd)
{
    if (!on()) return snd;
    return HIB(g.puckvz[0]) >= 6 ? (int16_t)SYM_SFXstdef : 0x13;   /* (99h: its stick sound; 98h: its pass, the cartridge's flat one) */
}

/* ---- passtoa0 (551CF) ---- */

/* the PC's passtoa0: the cartridge's meeting in time t (eighths of a second), with the PC's root clamped at 0 for a negative
 * discriminant, t at least 1 (the cartridge's: a negative t is 3 seconds), the hop min(t, 12), over 6 halved plus a random half
 * (the cartridge's: t, at most 12), and the velocity's 16.16 division in 32 bits. 1: done */
int pass_toa0(struct SortObj *p, struct SortObj *o)
{
    if (!on()) return 0;
    if (!(g.gmode & (1 << gmhl))) loadTeamStruct(o, NULL)->tmpasses++;
    g.passReceiverPlayerNum = (uint16_t)p->SCnum;
    assinsert(apassrec, p);
    int16_t hx, hy;
    GetHot(p, &hx, &hy);
    int16_t dx = (int16_t)(hx + p->Xpos - puckx()), ax = (int16_t)(dx >> 2);
    int16_t dy = (int16_t)(hy + p->Ypos - pucky()), ay = (int16_t)(dy >> 2);
    int16_t vx = (int16_t)(((int32_t)p->Xvel * 0xF0) >> 16), vy = (int16_t)(((int32_t)p->Yvel * 0xF0) >> 16);
    int16_t j = (int16_t)(2 * (vy * ay + vx * ax));
    int sp = (int16_t)g.passspeed >> 2;
    int16_t k = (int16_t)(vx * vx + vy * vy - sp * sp);
    int32_t r = (int32_t)((uint32_t)(j * j) - (((uint32_t)(int32_t)k * (uint32_t)(ay * ay + ax * ax)) << 2));   /* (wrapping as the PC's imul) */
    r = r > 0 ? Sroot((uint32_t)r) : 0;
    k = (int16_t)(k >> 2);
    if (!k) k = 1;
    int16_t t = 0;
    for (int n = 0; n < 2; n++) {
        t = (int16_t)(((int16_t)r - j) / k);               /* (the PC's s.t = r: a short first) */
        r = -r;
        if (t >= 0) break;
    }
    if (t <= 0) t = 1;
    if (t > 0x18) t = 0x18;
    int drop = moves_drop_time(&t);                        /* (RULE_DROPPASS 2: 95G's drop pass, 4 times as long) */
    int n = t < 0xC ? t : 0xC;
    if (n > 6) n = (n + 1) / 2 + randomd0((uint16_t)(n / 2));
    g.puckvz[0] = (uint16_t)(((uint8_t)n << 8) | (g.puckvz[0] & 0xFF));
    if (drop && t >= 0xC) g.puckvz[0] = 0;
    SET_HIB(p->temp1, (t << 3) - 0xA);
    g.puckx_nopuck = (uint8_t)(HIB(p->temp1) - 6);
    int32_t mx = ((vx * t) >> 1) + dx, my = ((vy * t) >> 1) + dy;
    p->temp3 = (int16_t)(puckx() + (int16_t)mx);
    p->temp4 = (int16_t)(pucky() + (int16_t)my);
    int tt = (int16_t)(t * 0x78);
    g.puckvx = (uint16_t)(int16_t)((int32_t)((uint32_t)mx << 16) / tt);
    g.puckvy = (uint16_t)(int16_t)((int32_t)((uint32_t)my << 16) / tt);
    return 1;
}

/* ---- chk4pass (55493) ---- */

/* the PC's chk4pass: may computer carrier o pass to a random team-mate? 1 he passed (his assignment ends), 0 not; -1 the rule off */
int chk4pass_pc(struct SortObj *o)
{
    if (!on()) return -1;
    lane_to = NULL;
    if (!g.threat && randomd0((uint16_t)((o->spodds >> 1) + 0x10)) > 9) return 0;
    int16_t n = (int16_t)randomd0(6);
    if (o->SCnum >= 6) n = (int16_t)(n + 6);
    if (n == o->SCnum) return 0;
    struct SortObj *q = sortobj(n), *lane = NULL;
    if (q->position <= 0 || (q->pflags2 & 4) || PFLAG(q, pfalock)) return 0;
    int x = ppx(), y = ppy();
    /* behind or in front of his own net: not across the slot; from behind it, to a mate out wide, not to the other wing over the goal line */
    if (o->position != 0 && ((PFLAG(o, pfgoal) != 0) ^ (y > 0)) && abs(x) <= 0x32 && abs(y) > 0xAC) {
        if (abs(y) < 0xEB) return 0;
        int qx = PX(q), qy = PY(q);
        if (abs(qx) < 0x3C) return 0;
        if ((x ^ qx) < 0 && ((abs(qy) - 0xE8) ^ (abs(y) - 0xE8)) < 0) return 0;
    }
    int d0 = PY(q), d1 = PY(o);
    if (!PFLAG(o, pfgoal)) { d0 = -d0; d1 = -d1; }
    if ((g.gmode & (1 << gmoffs)) && ((d0 - 0x4E) ^ (d1 - 0x4E)) < 0) {   /* across the blue line (offsides on): only a drop pass */
        if (!moves_pass_lane(o, q)) return 0;
        lane = q;
    } else if (d0 <= 0x4E) {
        d0 -= d1;
        if (d0 < -0xF) {                                   /* well behind him: only a drop pass */
            if (!moves_pass_lane(o, q)) return 0;
            lane = q;
        }
    }
    /* (the PC's two line pass rule, gameopts bit 3: no pass back over the red line to a mate flagged past it (pflags2 bit 7,
     * MarkTwoLinePlayers) when d1 < -4Eh and d0 > 0. The 94 game has no two line pass option, the PC's is off by default: never) */
    int qd = vtoa((int16_t)(x - PX(q)), (int16_t)(y - PY(q)));   /* (q's puckdir) */
    g.passdir = (uint16_t)(int8_t)(qd ^ 4);
    int far = dist(x - PX(q), y - PY(q));                  /* (q's puckdist) */
    const struct SortObj *a = sortobj(o->SCnum < 6 ? 6 : 0);
    for (int i = 0; i < 6; i++, a++) {                     /* an opponent as near the puck that way */
        int c = dist(x - PX(a), y - PY(a));
        if (c > far) continue;
        int ad = vtoa((int16_t)(x - PX(a)), (int16_t)(y - PY(a)));
        int d = (int16_t)((int16_t)g.passdir - (int8_t)(ad ^ 4));
        d = (d + 1) & 7;
        if (d == 1) return 0;
        if (o->position == 0) {                            /* a goalie's pass: none near the lane */
            if (c < 0x1E) return 0;
            if (d <= 2 && c < 0x3C) return 0;
            if ((d == 3 || d == 7) && c < 0x28) return 0;
        }
    }
    lane_to = lane;
    dopass(o);
    lane_to = NULL;
    if (o->position == 0) return 0;
    assexit(o);
    return 1;
}

/* ---- the receiver: asspassrec (50F3F), skatetopuck, PassCompleted ---- */

/* PassCompleted: a pass of his own team's (passplayer) reached p; no pass in flight now */
static void pass_completed(struct SortObj *p)
{
    int16_t pp = (int16_t)g.passReceiverPlayerNum;
    if (pp >= 0 && (pp < 6) == (p->SCnum < 6) && !(g.gmode & (1 << gmhl))) loadTeamStruct(p, NULL)->tmpasscomp++;
    ST_W(g.passReceiverPlayerNum);
}

/* the PC's skatetopuck for the receiver: every 10 frames (5 a goalie) to where the puck will be (avdgoal: the cartridge's), but
 * straight at it when it is carried slowly within 18h (the PC's measure); a sweep check at a puck coming at him from 30 to 38 out
 * (a fast one straight at him 1 in 4) */
static void skatetopuck_pc(struct SortObj *o)
{
    int16_t x = (int16_t)((HIB(puckvx()) >> 1) + puckx()), y = (int16_t)((HIB(puckvy()) >> 1) + pucky());
    SET_HIB(o->temp2, HIB(o->temp2) - elapsed);
    if (HIB(o->temp2) >= 0) goto ex;
    SET_HIB(o->temp2, HIB(o->temp2) + (o->position == 0 ? 5 : 10));
    avdgoal(&x, &y, o);
    if (puckc() < 0 || abs(puckvx()) > 0x12C || abs(puckvy()) > 0x12C || dist(cart_pc_x(x) - PX(o), cart_pc_y(y) - PY(o)) > 0x18) {
        int16_t hx, hy;
        GetHot(o, &hx, &hy);
        int16_t dx = (int16_t)(x - ((int8_t)hx + HIB(o->Xvel)) - o->Xpos), dy = (int16_t)(y - ((int8_t)hy + HIB(o->Yvel)) - o->Ypos);
        o->temp2 = (int16_t)(((uint16_t)o->temp2 & 0xFF00) | (uint8_t)vtoa(dx, dy));
    } else
        o->temp2 = (int16_t)(((uint16_t)o->temp2 & 0xFF00) | (uint8_t)vtoa((int16_t)(ppx() - PX(o)), (int16_t)(ppy() - PY(o))));
    if (o->position == 0) goto ex;
    if (vtoa(puckvx(), puckvy()) == ((uint16_t)o->facedir ^ 4) && (abs(puckvx()) >= 0xFA0 || abs(puckvy()) >= 0xFA0) && randomd0(4)) goto ex;
    {
        int dx = ppx() - PX(o), dy = ppy() - PY(o);
        if (vtoa((int16_t)dx, (int16_t)dy) != (uint16_t)o->facedir) goto ex;
        unsigned d = (unsigned)(dx * dx + dy * dy);
        if (d <= 30 * 30 || d > 38 * 38) goto ex;
    }
    Sweepcheck(o);
    return;
ex:
    doplayeracc((uint8_t)o->temp2, o);
}

/* the cartridge's computer one-timer chance in asspassrec (src/logic.c), kept with the PC's receiving: 1 he went for it */
static int cart_onetimer(struct SortObj *o)
{
    o->temp4 = (int16_t)(o->temp4 + 1);
    if (o->temp4 > 0) return 0;
    if ((int16_t)g.onetimerplayer >= 0 || o->position == 0) return 0;
    o->temp4 = 0;
    uint16_t t = PFLAG(o, pfteam) ? 2 : 1;
    if (t == g.cont1team || t == g.cont2team || PuckOnAttackHalf(o)) return 0;
    int16_t y = o->Ypos;
    if (!PFLAG(o, pfgoal)) y = (int16_t)-y;
    if ((y < 0x58 || y > 0x108) && randomd0(8) != 0) return 0;
    g.inputjoy = 0xFFFF;
    assreplace(aonetimer, o);
    return 1;
}

/* the PC's asspassrec: the receiver waits until the puck is his or someone's, or until its meeting time (temp1's high byte) is 5
 * frames past (a pad player 25); a computer one skates to a slow loose puck (skatetopuck). The pass is completed when he has it
 * (PassCompleted, not puckglue's count). 1: done (the PC's), 0 the rule off */
int asspassrec_pc(struct SortObj *o)
{
    if (!on()) return 0;
    if (PFLAG(o, pfalock)) return 1;
    if (g.gmode & (1 << gmclock)) { assexit(o); donothing(o); return 1; }
    SET_HIB(o->temp1, HIB(o->temp1) - elapsed);
    if (PFLAG(o, pfjoycon)) {                              /* (assonetimer's start: the pad player waits) */
        if (puckc() < 0 && HIB(o->temp1) >= -0x19) return 1;
        if (puckc() == o->SCnum) pass_completed(o);
        ST_W(g.passReceiverPlayerNum);
        o->pflags &= (uint8_t)~(1 << pfdoff);
        assexit(o);
        return 1;
    }
    if (PFLAG(o, pfna)) {
        o->pflags &= (uint8_t)~((1 << pfna) | (1 << pfdoff));
        o->pflags |= 1 << pfdoff;                          /* no deceleration */
        o->temp2 = 8;
        o->temp4 = -2;                                     /* (the cartridge's one-timer chance's count) */
    }
    if (puckc() < 0) {
        if (cart_onetimer(o)) return 1;
        if (abs(puckvx()) < 0x168 && abs(puckvy()) < 0x168) skatetopuck_pc(o);
        if (HIB(o->temp1) >= -5) return 1;
    }
    o->pflags &= (uint8_t)~(1 << pfdoff);
    assexit(o);
    if (puckc() == o->SCnum) { pass_completed(o); return 1; }
    if (puckc() >= 0) ST_W(g.passReceiverPlayerNum);
    return 1;
}

/* puckglue: the PC counts a completed pass in asspassrec, not here, and the pass stays in flight until then. 1: the PC's */
int pass_glue(void) { return on(); }

/* wallcoll, the puck: any touch of the boards ends the pass in flight (passplayer -1) */
void pass_wall(void)
{
    if (on()) ST_W(g.passReceiverPlayerNum);
}
