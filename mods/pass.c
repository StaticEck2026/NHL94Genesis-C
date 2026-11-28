/* NHL 95 PC's passing in the 94 game (RULE_PASSING 1, src/rules.h) and its one-timer (RULE_ONETIMER 1); 0 is the cartridge's
 * (native/vanilla/mods.c has its answers).
 *
 * Traced from NHL95PC src/engine/pass/pass.asm (dopass 54DF4, passtoa0 551CF, chk4pass 55493, ScatterPass, PassLaneChk 54C09),
 * input/input.asm (asspassrec 50F3F, PassCompleted), skate/EvadePlayers.c (skatetopuck) and dopass.c (wallcoll 587D3's
 * passplayer). The PC's ratings are half the cartridge's (its passacc and spodds 0-15, the cartridge's 0-1Eh: AttributeCalc's
 * rating * 5), so its formulas take the cartridge's halved, as mods/moves.c does. Places and distances the PC measures on its own
 * rink (chk4pass, skatetopuck) are measured there here too (mods/pccoord.h), with the PC's numbers.
 *
 * What stays the cartridge's (deliberately): the receiver choice in dopass (the PC's is the same test: within one step of passdir,
 * 10000h unless straight, the nearest), measured on the cartridge's rink; the one-timer pass (A, sflags5 bit 3) unless RULE_ONETIMER; the square root
 * (Sroot for the PC's IntSqrt: only the clamp of a negative root to 0 is the PC's); avdgoal (the cartridge's nets); the sounds (the
 * PC's 98h and 99h are samples of its own sound bank: here the cartridge's flat pass sound and its stick deflection, which is what
 * the PC's 99h is elsewhere, doshot's miss and a stick deflection).
 *
 * No state beyond the game's own RAM: chk4pass's drop pass target (the PC's passlane byte and word 48h) lives only for the dopass
 * chk4pass makes, as the PC's can be read only there (chk4pass clears it first, and a pad player's dopass does not read it).
 *
 * RULE_ONETIMER, traced from input/input.asm: doinput 504DA (the C with the puck in flight: restorepl to the receiver, onetimerflag
 * set; the armed receiver's pad aims, passdir), assonetimer 50B55 (asspassrec's for an armed or a pad receiver) with its blade
 * tables, OneTimerChk 50E5C (a computer team's receiver), the fake (SPAfakeotf / SPAfakeotb, PC SPA 1355h / 138Dh: mods/anims.c)
 * and A with the puck (the PC's doinput: SetLCmode at once, but in a penalty shot). With it alone the receiving is the PC's
 * (asspassrec, PassCompleted, the boards), skatetopuck RULE_PASSING's. Deliberately not the PC's: the fake is B or A in the
 * wind up's first two frames, taken in doinput before the cartridge's B and A see it (the PC's own A and B, Holdplayer and
 * changeplayer, run before its assonetimer and leave a pad player's fake all but unreachable); the PC's team one-timer tries
 * (+16h) have no field (its +18h is tmOneTimers); assonetimer's clear of the receiver's byte 46h (no such field); the PC's ticks
 * are cartridge frames; the cartridge's computer one-timer pass (chk4shot, sflags5) stays. The armed flag is the one state
 * (PASS_STATE_SIZE, every save and rollback). */
#include "pccoord.h"
#include "game.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "anims.h"
#include <stdlib.h>

#define PFLAG(o, b) ((o)->pflags & (1 << (b)))
#define BUT_B 0x10
#define BUT_C 0x20
#define BUT_A 0x40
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
static int ot(void) { return RULE(RULE_ONETIMER) == 1; }
static int rec_pc(void) { return on() || ot(); }         /* (the PC's receiving: RULE_ONETIMER's one-timer lives in it) */

static struct SortObj *lane_to;                          /* chk4pass's drop pass target for its dopass (the PC's passlane, word 48h) */
static uint8_t otflag;                                   /* RULE_ONETIMER: the PC's onetimerflag (in every state: PASS_STATE_SIZE) */
static int16_t fake_sc = -1;                             /* RULE_ONETIMER: a pad receiver's B or A this frame, for his assonetimer */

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

/* ---- RULE_ONETIMER: NHL 95 PC's one-timer (assonetimer 50B55, OneTimerChk 50E5C, doinput 504DA's C) ---- */

/* the stick blade from the skater by facing (game_saveload.asm assonetimer_blade, x, y pairs: the PC's pixels) */
static const int8_t blade[8][2] = { { -6, 12 }, { 14, 12 }, { 19, -2 }, { 15, -7 }, { 6, -11 }, { -10, -12 }, { -17, -7 }, { -18, 4 } };

static int ot_spa(uint16_t spa) { return spa == MA_SPA(MA_ONETIMEF) ? 1 : spa == MA_SPA(MA_ONETIMEB) ? 2 : 0; }

/* OneTimerChk: may computer receiver p one-time the pass? In the attacking zone (|y| 4Fh-DDh on the side he attacks) with the other
 * team's goalie in; across from the goalie (another x) one out beyond 12 always, else 1 in 3 (1 in 2 beyond 6) */
static int onetimerchk(const struct SortObj *p)
{
    int y = PY(p), ay = abs(y);
    if (ay <= 0x4E || ay >= 0xDE || !((y < 0) ^ (PFLAG(p, pfgoal) != 0))) return 0;
    if ((int16_t)team_struct(!PFLAG(p, pfteam))->tmgoalie < 0) return 0;
    int base = p->SCnum < 6 ? 6 : 0, i = 0;
    for (; i < 6; i++) if (sortobj(base + i)->position == 0) break;
    const struct SortObj *gk = sortobj(base + i);         /* (none: the PC reads the object after the six, as here) */
    int n = 3;
    if (PX(p) != PX(gk)) {
        int x = abs(PX(gk));
        if (x > 12) return 1;
        if (x > 6) n = 2;
    }
    return randomd0((uint16_t)n) == 0;
}

/* assonetimer: the receiver's one-timer, armed (onetimerflag). Not swinging yet: from 16h before the meeting to 10 after (a computer
 * player in the attacking zone, 46h in) the wind up toward the net from where the puck will be. Swinging: a pad player's B or A in
 * its first two frames fakes it; the swing steps on as the puck nears the stick blade (on the wind up's frame once 4 past the
 * meeting or within 20, on the next within 16), and within 10 (12 once 10 past) he shoots: shotspd / 2 + 1Eh, the frame after the
 * wind up. The PC's SPAnum counts frames by 2, the cartridge's by 4 bytes: the PC's 0, 2, 4 are 0, 4, 8 here */
static void assonetimer_pc(struct SortObj *p, int fake)
{
    int t1 = HIB(p->temp1);
    if (puckc() >= 0 || t1 < -0x19) {
        if (puckc() == p->SCnum) pass_completed(p);
        ST_W(g.passReceiverPlayerNum);
        p->pflags &= (uint8_t)~(1 << pfdoff);
        assexit(p);
        otflag = 0;
        return;
    }
    if (!otflag) return;
    int k = ot_spa(p->SPA);
    if (k || p->SPA == MA_SPA(MA_FAKEOTF) || p->SPA == MA_SPA(MA_FAKEOTB)) {
        if (k && fake && (int16_t)p->SPAnum <= 4) {
            g.sflags &= (uint16_t)~HI(sfssdir);
            p->pflags |= 1 << pfalock;
            p->SPA = MA_SPA(k == 1 ? MA_FAKEOTF : MA_FAKEOTB);
            otflag = 0;
        }
        p->nopuck[0] = 5;
        int d = p->facedir & 7;
        int flip = (p->attribute & HI(3)) != 0;
        if (flip) d = (8 - d) & 7;
        int bx = flip ? -blade[d][0] : blade[d][0], by = blade[d][1];
        int dx = PX(p) + bx - ppx(), dy = by + PY(p) - ppy();
        int d2 = dx * dx + dy * dy;
        if ((p->SPAnum == 0 && (t1 < -4 || d2 < 0x190)) || (p->SPAnum == 4 && d2 < 0x100)) {
            p->SPAcnt = 0;
            updateanim(p);
        }
        if (d2 > 0x64 && (d2 > 0x90 || t1 >= -10)) return;
        if ((int16_t)g.passdir > 8) g.passdir = 8;
        g.passspeed = (uint16_t)(((p->shotspd >> 1) >> 1) + 0x1E);   /* (the PC's shotspd / 2, its half scale) */
        p->SPAnum = 8;
        p->SPAcnt = 4;
        updateanim(p);
        loadTeamStruct(p, NULL)->tmOneTimers++;            /* (the PC's team +18h; its +16h, the tries, has no field here) */
        g.Crowdlevel = (uint16_t)(g.Crowdlevel + 0x64);
        a2touchpuck(p, sortobj(puckscnum));
        doshot(p);
        pass_completed(p);
        p->pflags &= (uint8_t)~(1 << pfdoff);
        assexit(p);
        otflag = 0;
        return;
    }
    if (t1 > 0x16 || t1 < -10) return;
    if (!PFLAG(p, pfjoycon)) {
        if (PFLAG(p, pfgoal) && PY(p) < 0x46) return;
        if (!PFLAG(p, pfgoal) && PY(p) > -0x46) return;
    }
    int t = (int16_t)((t1 + 0xA) << 4);
    int x = cart_pc_x((int16_t)(((puckvx() * t) >> 16) + puckx()));
    int y = cart_pc_y((int16_t)(((t * puckvy()) >> 16) + pucky()));
    int c = (PFLAG(p, pfgoal) ? 0xE8 : -0xE8) - y;
    SetSPA(p, MA_SPA(Findhittype(vtoa((int16_t)-x, (int16_t)c), p) ? MA_ONETIMEF : MA_ONETIMEB));
}

/* doinput, a pad player not carrying the puck (after the faceoff and line change tests): 1 when this took the input. The pass
 * receiver's B or A early in his wind up is the fake (taken for his assonetimer, and B's let go then ignored); a locked receiver
 * aims with the pad; the passer's (or a team-mate's) C with the puck loose gives the pad to the receiver, a computer skater, and
 * arms the one-timer (restorepl). The PC's own A (Holdplayer) and B (changeplayer) come before its C, as here */
int onetimer_input(uint16_t d1, struct SortObj *o)
{
    if (!ot() || puckc() == o->SCnum || (g.gmode & (1 << gmclock))) return 0;
    int16_t pp = (int16_t)g.passReceiverPlayerNum;
    int locked = PFLAG(o, pfalock) != 0;
    if (pp == o->SCnum) {
        if (otflag && (d1 & (BUT_B | BUT_A)) && ot_spa(o->SPA) && (int16_t)o->SPAnum <= 4 && o->asslist[o->assnum] == apassrec) {
            fake_sc = o->SCnum;
            if (d1 & BUT_B) o->pflags3 |= 0x40;            /* (the cartridge's B switches on its let go: not this one) */
            return 1;
        }
        if (locked && otflag && !(d1 & BUT_B)) g.passdir = (uint16_t)(g.TempWord1 & 0xF);
        return 0;
    }
    if (d1 & BUT_B) return 0;
    if (!locked && ((d1 & BUT_A) || o->position == 0)) return 0;
    if (puckc() >= 0 || !(d1 & BUT_C) || pp < 0 || pp > 0xB) return 0;
    struct SortObj *q = sortobj(pp);
    if ((pp < 6) != (o->SCnum < 6) || PFLAG(q, pfjoycon) || (q->pflags2 & 4)) return 0;
    if (locked && q->position <= 0) return 0;
    if ((uint16_t)o->SCnum == g.c1playernum) setc1player((uint16_t)pp);
    else setc2player((uint16_t)pp);
    otflag = 1;
    return 1;
}

/* doinput_onetimer (a skater on the pad, not the carrier): C is a burst; the armed receiver aims with the pad, not skating. 1: done */
int onetimer_noswitch(uint16_t d1, struct SortObj *o)
{
    if (!ot()) return 0;
    if ((int16_t)g.passReceiverPlayerNum == o->SCnum) {
        if (d1 & BUT_C) burst(o);
        if (otflag) { g.passdir = (uint16_t)(g.TempWord1 & 0xF); return 1; }
    } else if (d1 & BUT_C) {
        burst(o);
        return 1;
    }
    doplayeracc(g.TempWord1, o);
    return 1;
}

/* doinput's carrier, A pressed: the PC's line change at once (SetLCmode), not in a penalty shot (1: done). With the rule on the
 * cartridge's A (held: line change and a one-timer pass; let go: a one-timer pass) is not asked */
int onetimer_carrier_a(uint16_t d1, struct SortObj *o)
{
    if (!ot() || !(d1 & BUT_A) || (g.BA_PS_flags & HI(2))) return 0;
    SetLCmode(o);
    return 1;
}

/* doshot: 1 for the PC's forehand one-timer, 2 its backhand (a loose puck is his to shoot; the backhand a slap, a quarter slower) */
int onetimer_shot(const struct SortObj *o) { return ot() ? ot_spa(o->SPA) : 0; }

/* dopass, and the puck on the boards: the one-timer is off */
void onetimer_off(void) { if (ot()) otflag = 0; }

/* the PC's asspassrec: the receiver waits until the puck is his or someone's, or until its meeting time (temp1's high byte) is 5
 * frames past (a pad player 25, a one-timer's too); a computer one skates to a slow loose puck (skatetopuck, RULE_PASSING). The pass
 * is completed when he has it (PassCompleted, not puckglue's count). With RULE_ONETIMER the PC's one-timer (OneTimerChk for a
 * computer team, assonetimer), else the cartridge's computer one-timer chance. 1: done, 0 both rules off */
int asspassrec_pc(struct SortObj *o)
{
    if (!rec_pc()) return 0;
    int fake = fake_sc == o->SCnum;
    if (fake) fake_sc = -1;
    if (PFLAG(o, pfalock)) return 1;
    if (g.gmode & (1 << gmclock)) { otflag = 0; assexit(o); donothing(o); return 1; }
    SET_HIB(o->temp1, HIB(o->temp1) - elapsed);
    if (PFLAG(o, pfjoycon)) { assonetimer_pc(o, fake); return 1; }
    if (PFLAG(o, pfna)) {
        o->pflags &= (uint8_t)~((1 << pfna) | (1 << pfdoff));
        o->pflags |= 1 << pfdoff;                          /* no deceleration */
        o->temp2 = 8;
        if (ot()) {
            uint16_t t = PFLAG(o, pfteam) ? 2 : 1;
            if (puckc() < 0 && g.cont1team != t && t != g.cont2team && onetimerchk(o)) otflag = 1;
        } else
            o->temp4 = -2;                                 /* (the cartridge's one-timer chance's count) */
    }
    if (otflag) { assonetimer_pc(o, 0); return 1; }
    if (puckc() < 0) {
        if (!ot() && cart_onetimer(o)) return 1;
        if (on() && abs(puckvx()) < 0x168 && abs(puckvy()) < 0x168) skatetopuck_pc(o);
        if (HIB(o->temp1) >= -5) return 1;
    }
    o->pflags &= (uint8_t)~(1 << pfdoff);
    assexit(o);
    otflag = 0;
    if (puckc() == o->SCnum) { pass_completed(o); return 1; }
    if (puckc() >= 0) ST_W(g.passReceiverPlayerNum);
    return 1;
}

size_t pass_state_save(uint8_t *out) { out[0] = otflag; return PASS_STATE_SIZE; }

int pass_state_load(const uint8_t *in)
{
    if (!in) { otflag = 0; return 0; }
    if (in[0] > 1) return -1;
    otflag = in[0];
    return 0;
}

/* puckglue: the PC counts a completed pass in asspassrec, not here, and the pass stays in flight until then. 1: the PC's */
int pass_glue(void) { return rec_pc(); }

/* wallcoll, the puck: any touch of the boards ends the pass in flight (passplayer -1) */
void pass_wall(void)
{
    if (rec_pc()) ST_W(g.passReceiverPlayerNum);
}
