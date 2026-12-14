/* Fighting, from NHL Hockey 93 (NHLPA93Genesis logic93.asm / hockey93.asm: checkfight, SetInst, fightinput,
 * assfight, chkhit, assfwatch and the fight animations in frames93.asm). The 94 cartridge keeps the fight
 * sprites (SPFgloves, SPFfight, SPFfinjury), the penalties (PenFighting $26, PenFighting2 $28, the
 * instigator $2A), the pf2fight flag and the ready made handles, and has dropped the rest: this puts the 93
 * code back, behind RULE_FIGHT (0 the cartridge's game, with no fights).
 *
 * The animations are not in the 94 ROM's SPAlist, so they are built here (fight_spa_table) and a SPA of
 * FIGHT_SPA or above is looked up in them (spa_table, used by updateanim).
 *
 * Not put back: the fight banner of the fighters' names (print only). The gloves on the ice: the 94 cartridge kept 93's
 * glovestruct (video.c, g.pads[6]) drawn at glovecords, but its picture SPFgloves is a blank tile like the fight frames:
 * mods/fight/host/fight93.c draws NHLPA 93's. */
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include <string.h>

/* ---- the fight animations (frames93.asm) ---- */
#define FIGHT_SPA 0x4000u                                 /* the first of them; one every $80 */
#define SPA_STRIDE 0x80
#define PFLAG(o, bit) (((o)->pflags >> (bit)) & 1)
enum { FA_FIGHT, FA_FGRAB, FA_FHELD, FA_FHIGH, FA_FLOW, FA_FHITH, FA_FHITL, FA_FFALL, FA_FINJURY, FA_COUNT };
#define SPAfight_ (FIGHT_SPA + FA_FIGHT * SPA_STRIDE)
#define SPAfgrab_ (FIGHT_SPA + FA_FGRAB * SPA_STRIDE)
#define SPAfheld_ (FIGHT_SPA + FA_FHELD * SPA_STRIDE)
#define SPAfhigh_ (FIGHT_SPA + FA_FHIGH * SPA_STRIDE)
#define SPAflow_ (FIGHT_SPA + FA_FLOW * SPA_STRIDE)
#define SPAfhith_ (FIGHT_SPA + FA_FHITH * SPA_STRIDE)
#define SPAfhitl_ (FIGHT_SPA + FA_FHITL * SPA_STRIDE)
#define SPAffall_ (FIGHT_SPA + FA_FFALL * SPA_STRIDE)
#define SPAfinjury_ (FIGHT_SPA + FA_FINJURY * SPA_STRIDE)

#define F SPFfight
static const int16_t fa_fight[2][10] = { { F, 8, F + 1, 8, F + 2, 8, F + 3, -6 }, { F, 8, F + 1, 8, F + 2, 8, F + 8, -6 } };
#define A (F + 3)
static const int16_t fa_fgrab[2][10] = { { A + 1, 28, A, -4 }, { A + 6, 28, A + 5, -4 } };
static const int16_t fa_fheld[2][10] = { { A + 1, 30, A, -4 }, { A + 6, 30, A + 5, -4 } };
static const int16_t fa_fhigh[2][10] = { { A + 2, 6, A + 3, 16, A + 2, 4, A, -16 }, { A + 7, 6, A + 8, 16, A + 7, 4, A + 5, -16 } };
static const int16_t fa_flow[2][10] = { { A + 2, 6, A + 4, 16, A + 2, 4, A, -16 }, { A + 7, 6, A + 9, 16, A + 7, 4, A + 5, -16 } };
static const int16_t fa_fhith[2][10] = { { A + 11, 16, A, -8 }, { A + 11, 16, A + 5, -8 } };
static const int16_t fa_fhitl[2][10] = { { A + 10, 16, A, -8 }, { A + 10, 16, A + 5, -8 } };
#define FA (F + 14)
#define FB SPFfinjury
static const int16_t fa_ffall[1][10] = { { FA, 8, FA + 1, 8, FA + 2, 200, FA + 2, -2 } };
static const int16_t fa_finjury[1][40] = { { FA, 8, FA + 1, 8, FA + 2, 20, FB, 8, FB + 1, 8, FB + 2, 8, FB + 3, 10, FB + 4, 10, FB + 5, 10,
                                             FB + 3, 10, FB + 4, 10, FB + 5, 10, FB + 3, 10, FB + 4, 10, FB + 5, 10, FB + 3, 10, FB + 4, 10, FB + 5, -400 } };

static uint8_t fight_spa_tab[FA_COUNT][SPA_STRIDE];       /* each: 8 direction offsets, the attribute word, the frame / time lists */

static void put(uint8_t *t, int at, int16_t v) { t[at] = (uint8_t)((uint16_t)v >> 8); t[at + 1] = (uint8_t)v; }

/* an animation of 1 or 2 lists: directions 0-2 take the first, 3-7 the second (a single list is all of them) */
static void build(int n, const int16_t *l0, const int16_t *l1, int len0, int len1)
{
    uint8_t *t = fight_spa_tab[n];
    int at = 0x12, o0 = at;
    memset(t, 0, SPA_STRIDE);
    for (int i = 0; i < len0; i++, at += 2) put(t, at, l0[i]);
    int o1 = o0;
    if (l1) {
        o1 = at;
        for (int i = 0; i < len1; i++, at += 2) put(t, at, l1[i]);
    }
    for (int d = 0; d < 8; d++) put(t, d * 2, (int16_t)((d < 3 || !l1) ? o0 : o1));
    put(t, 0x10, 0);                                      /* attributes: no loop */
}

static int len_of(const int16_t *l) { int n = 0; do n += 2; while (l[n - 1] >= 0); return n; }

static void fight_spa_init(void)
{
    static int done;
    if (done) return;
    done = 1;
#define TWO(id, a) build(id, a[0], a[1], len_of(a[0]), len_of(a[1]))
    TWO(FA_FIGHT, fa_fight); TWO(FA_FGRAB, fa_fgrab); TWO(FA_FHELD, fa_fheld); TWO(FA_FHIGH, fa_fhigh);
    TWO(FA_FLOW, fa_flow); TWO(FA_FHITH, fa_fhith); TWO(FA_FHITL, fa_fhitl);
    build(FA_FFALL, fa_ffall[0], NULL, len_of(fa_ffall[0]), 0);
    build(FA_FINJURY, fa_finjury[0], NULL, len_of(fa_finjury[0]), 0);
}

/* A player out for the game lies bleeding (Abdul 2026-12-06: "out for game injuries have the bloody sprite"): with fighting on,
 * FallDown's SPAinjuryfall for a game injury plays NHLPA 93's SPAinjury1 instead (frames93.asm: the fall back, then lying
 * bleeding), drawn with NHL 93's SPFinjury1 frames (mods/fight/host/fight93.c, FIGHT_BLEED_ART; 94's own clean ones without the
 * cartridge). The SPA stays SPAinjuryfall, so every test of it is the cartridge's; pf2inj marks him (the NHL 94 cartridge's
 * fight mod does the same: mods/fight FightGameInjury). */
#ifndef pf2inj
#define pf2inj 6
#endif
#define FI SPFinjury1
static const int16_t bleed[2][32] = {
    { SPFfallback, 6, SPFfallback + 1, 6, SPFfallback + 2, 30, FI, 10, FI + 1, 10, FI + 2, 10, FI + 3, 8, FI + 4, 8, FI + 5, 8,
      FI + 3, 8, FI + 4, 8, FI + 5, 8, FI + 3, 8, FI + 4, 8, FI + 5, -900 },
    { SPFfallback + 16, 6, SPFfallback + 17, 6, SPFfallback + 18, 30, FI + 6, 10, FI + 7, 10, FI + 8, 10, FI + 9, 8, FI + 10, 8, FI + 11, 8,
      FI + 9, 8, FI + 10, 8, FI + 11, 8, FI + 9, 8, FI + 10, 8, FI + 11, -900 } };

int fight_bleeding(const struct SortObj *o)                /* (his frames: also once the animation has ended on its last) */
{
    return fight_mode() && (o->pflags2 & (1 << pf2inj));
}

void fight_game_injury(struct SortObj *o)
{
    if ((g.sflags7 & (1 << 5)) && fight_mode()) o->pflags2 |= 1 << pf2inj;
    else o->pflags2 &= (uint8_t)~(1 << pf2inj);
}

const uint8_t *spa_table_of(const struct SortObj *o)
{
    static uint8_t t[0x100];
    static int built;
    if (o->SPA != SPAinjuryfall || !fight_bleeding(o)) return spa_table(o->SPA);
    if (!built) {                                         /* (directions 7, 0-2 the first list, 3-6 the second: frames93.asm) */
        built = 1;
        int at = 0x12, o0 = at;
        for (int i = 0; i < 30; i++, at += 2) put(t, at, bleed[0][i]);
        int o1 = at;
        for (int i = 0; i < 30; i++, at += 2) put(t, at, bleed[1][i]);
        for (int d = 0; d < 8; d++) put(t, d * 2, (int16_t)((d < 3 || d == 7) ? o0 : o1));
        put(t, 0x10, 0);
    }
    return t;
}

/* the animation table of a SPA (SPAlist's entry, or one of the fight animations here) */
const uint8_t *spa_table(uint16_t spa)
{
    if (spa >= FIGHT_SPA && spa < FIGHT_SPA + FA_COUNT * SPA_STRIDE) {
        fight_spa_init();
        return fight_spa_tab[(spa - FIGHT_SPA) / SPA_STRIDE];
    }
    if (spa >= MOD_SPA) return mod_spa_table(spa);       /* (NHL 95's moves and the PC goalie, mods/moves/anims.c) */
    {   const uint8_t *t = pc_timing_table(spa);          /* (an extension's timing of a cartridge animation: none here) */
        if (t) return t; }
    return rom_ptr(SYM_SPAlist + spa);
}

/* The picture of a fight frame. The 94 cartridge kept the fight frames' numbers (SPFgloves 353 to SPFfinjury+5 376) but not their
 * art: each is one 8 x 8 sprite of tile 3749 (nothing to see), so a fighter was invisible. NHL 95 PC has no fights either (it gave
 * those numbers to its face off, anthem and goalie wall pictures). The fight's frames stay what the game counts (chkhit reads
 * them); only the picture is taken from the cartridge's own frames nearest each, in the fighter's facing (facedir 0-2 the right
 * hand list of the 93 tables, 3-7 the left): holding (SPFHold) for the gloves off, the stance, the grab and being held; hooking
 * (SPFhook) for the punches; stumbling (SPFstumble) for being hit; falling backward (SPFfallback) for the fall; injured on the ice
 * (SPFinjury1) for the injury. Any other frame is itself. */
#define SPFHold_ (SPFduck + 8)
uint16_t fight_frame_shown(uint16_t fr, int facedir)
{
    if (fr < SPFfight || fr >= SPFPen) return fr;
    int right = (facedir & 7) <= 2;
    int k = fr - SPFfight;                                /* 0-2 gloves off, 3 stance, 4 grab, 5-7 punch (wind up, high, low) ... */
    if (k >= 3 && k <= 7) right = 1;                      /* (A to A+4: the right hand list's own) */
    else if (k >= 8 && k <= 12) { right = 0; k -= 5; }    /* (A+5 to A+9: the left hand list's) */
    int d = right ? 2 : 6;
    if (k <= 4) return (uint16_t)(SPFHold_ + d);
    if (k <= 7) return (uint16_t)(SPFhook + d * 2 + (k == 5 ? 0 : 1));
    if (k == 13) return (uint16_t)(SPFstumble + d * 3 + 1);                    /* (A+10: hit low) */
    if (k <= 16) return (uint16_t)(k == 14 ? SPFstumble + d * 3 + 2 : SPFfallback + d * 4 + (k - 14));   /* (A+11 = FA: hit high or the fall's start; FA+1, FA+2 down) */
    return (uint16_t)(SPFinjury1 + (right ? 0 : 6) + (fr - SPFfinjury));       /* (FB: lying injured) */
}

/* ---- ui94.asm / logic: the fight's own state ---- */
#define pf2pen 4
#define pf2unav 2
#define pf2npc 5
#define pf2inj 6
#define PenFighting 0x26
#define PenFighting2 0x28
#define PenInstigator 0x2A
#define SFXhithigh 9
#define SFXhitlow 10
#define SFXcrowdcheer 0xB
#define SFXcrowdboo 0xC

/* the fighter a player is up against */
#define BUT_A 0x40
#define BUT_B 0x10
#define BUT_C 0x20
/* RULE_N4W_FIGHT_MOMENTUM: the last fight's winner's team (1 home, 2 visitors, 0 none), its period, the clock its 90 s end at */
static int mom_team, mom_gsp, mom_end;

static struct SortObj *opponent(struct SortObj *o) { return sortobj((uint16_t)o->impactp); }

static void clear_message_line(void)
{
    static const uint8_t s[6] = { 0, 6, 191, 0, 1, 0 };   /* logic93.asm:ClearMessageLine: printz CC_Font1Pri,0,1,0 */
    printz(s, sizeof s);
    eraser(0x28, 5, 0x7FF);
}

/* the fight's middle: 93's xc1 / yc1, which nothing else moves while 93's fight goes on (sfslock). In 94 with NHL 95 PC's
 * referee the view follows him to the penalty box (an extension's sets xc1 / yc1 to his place each frame), and the fighters,
 * skating to yc1, went with him up the ice (Abdul). So the fight keeps its own */
static int16_t fight_xc, fight_yc;

/* logic93.asm:chkhit. Fighter a3 against a0: when his frame changed, a punch frame in reach hits. */
static void chkhit(struct SortObj *a3, struct SortObj *a0)
{
    if (a3->frame == a3->oldframe) return;
    uint16_t f = a3->frame;
    if (f == SPFfight + 2) {                              /* the gloves are dropped */
        a3->pflags2 &= (uint8_t)~(1 << pf2npc);
        int16_t d0 = fight_xc;
        if (d0 >= 90) d0 = 90;
        if (d0 <= -90) d0 = -90;
        d0 >>= 2;
        if (d0 == 0) d0 = 1;
        int16_t y = (int16_t)(fight_yc >> 2);
        g.glovecords = (uint16_t)(((uint8_t)d0 << 8) | (uint8_t)y);
        return;
    }
    int16_t dx = (int16_t)(a3->Xpos - a0->Xpos), dy = (int16_t)(a3->Ypos - a0->Ypos);
    if (dx > 22 || dx < -22 || dy > 8 || dy < -8) return;
    struct SortObj *victim = a0, *puncher = a3;
    int hit = 0;                                          /* 1 high, 2 low, 3 grab */
    if (f == SPFfight + 6 || f == SPFfight + 6 + 5) hit = 1;
    else if (f == SPFfight + 7 || f == SPFfight + 7 + 5) hit = 2;
    else if (f == SPFfight + 4 || f == SPFfight + 4 + 5) hit = 3;
    if (!hit) return;
    if (hit == 3) {                                       /* grabbed: held */
        victim->pflags2 |= 1 << pf2aip;
        SetSPA(victim, SPAfheld_);
        return;
    }
    /* the crowd reacts, the victim is pushed back by the puncher's strength */
    g.Crowdlevel = (uint16_t)(g.Crowdlevel + 0x50);
    g.CwdExciteLvl = (uint16_t)(g.CwdExciteLvl + 0xA);
    uint32_t push = (uint32_t)(5 + (uint16_t)puncher->temp3) * 0x1F4u;
    int16_t pv = (int16_t)push;
    if (victim->facedir == 2) pv = (int16_t)-pv;
    victim->Xvel = (int16_t)(victim->Xvel + pv);
    victim->pflags2 |= 1 << pf2aip;
    victim->temp3 = (int16_t)(victim->temp3 - 1);
    if (victim->temp3 >= 0) {
        SetSPA(victim, hit == 1 ? SPAfhith_ : SPAfhitl_);
        sfx(hit == 1 ? SFXhithigh : SFXhitlow);
        return;
    }
    /* the victim lost the fight: the puncher's penalty becomes the fighting one, maybe an injury */
    for (uint8_t *r = g.PenBuf; r < g.PenBuf + sizeof g.PenBuf; r += 2) {
        if (r[0] == PenFighting && (r[1] & 0xF) == (uint8_t)puncher->SCnum) { r[0] = PenFighting2; break; }
    }
    g.PenCntDwn = 0x3C;
    puncher->temp3 = -1;
    g.Crowdlevel = (uint16_t)(g.Crowdlevel + 0x258);
    g.CwdExciteLvl = (uint16_t)(g.CwdExciteLvl + 0x1E);
    if (RULE(RULE_N4W_FIGHT_MOMENTUM)) {                   /* (rules: NOSE4Web's fight momentum: the puncher won) */
        mom_team = (puncher->pflags & (1 << pfteam)) ? 2 : 1;
        mom_gsp = (int16_t)g.gsp;
        mom_end = (int16_t)g.gameclock - 90;
    }
    int finj = RULE(RULE_N4W_FIGHT_INJURIES);              /* (rules: NOSE4Web's fight injuries: 1 out of 30, 2 always, 3 never) */
    uint16_t d0 = finj == 2 ? 0 : finj == 3 ? 0x7F : randomd0(finj == 1 ? 0x1E : 0x3C);
    if ((int8_t)d0 > (int8_t)puncher->checking) {         /* no injury: he falls, the crowd cheers a visitor's fall and boos a home player's */
        SetSPA(victim, SPAffall_);
        if (pccrowd_hook) pccrowd_hook(PCC_FIGHTCROWD, 0);              /* (no fights in 95 PC: the cartridge's cheer or boo) */
        song((int16_t)((victim->pflags & (1 << pfteam)) ? SFXcrowdcheer : SFXcrowdboo));
        return;
    }
    g.PenCntDwn = 0xB4;
    victim->pflags2 |= 1 << pf2inj;
    SetSPA(victim, SPAfinjury_);
    clear_message_line();
    setInjuryType(victim, victim, 1);                    /* (no FallDown random here: 1, not a fighting byte of 3) */
    struct Team *tm = team_struct((victim->pflags & (1 << pfteam)) != 0);
    tm->tmpdst[victim->pnum] = 0x112C;                    /* (over setInjuryType's result) */
    g.InjCntDown = 3;
}

/* logic93.asm:assfight. A fighter's assignment: strength from energy and fighting, a computer fighter
 * throws punches, both are pulled to the fight's x and y. */
void assfight(struct Team *tm, struct SortObj *o)
{
    (void)tm;
    if (!fight_mode()) return;
    if (PFLAG(o, pfalock)) return;
    if ((int16_t)g.PenCntDwn < 0) { donothing(o); return; }
    int first = PFLAG(o, pfna);
    o->pflags &= (uint8_t)~(1 << pfna);
    if (first) {
        uint16_t d0 = (uint16_t)((uint16_t)((uint16_t)getpde(o) * (uint16_t)(int16_t)(int8_t)o->fighting) >> 12);   /* (mulu.w: lsr.w works on the low word) */
        if ((int16_t)d0 <= 5) d0 = 5;
        o->temp3 = (int16_t)d0;
        o->temp2 = 0;
        o->temp4 = (int16_t)0xFFFF;
        if (o->facedir == 2) o->temp4 = 0x5A;             /* one of them shows the banner (not put back) */
    }
    o->temp4 = (int16_t)((uint16_t)o->temp4 - (uint16_t)elapsed);
    if (o->temp3 < 0) return;
    struct SortObj *a0 = opponent(o);
    fight_xc = (int16_t)(((int16_t)o->Xpos + (int16_t)a0->Xpos) >> 1);
    g.xc1 = (uint16_t)fight_xc;
    if (!PFLAG(o, pfjoycon)) {                            /* a computer fighter punches when the opponent is in range */
        int was = (o->pflags2 >> pf2aip) & 1;
        o->pflags2 |= 1 << pf2aip;
        if (!was) {
            int16_t d0 = (int16_t)(o->Xpos - a0->Xpos);
            d0 = (int16_t)(d0 + (o->Xvel >> 8));
            d0 = (int16_t)(d0 - (a0->Xvel >> 8));
            if (d0 <= 20 && d0 >= -20) {
                uint16_t r = randomd0(8);
                if (r > 2) r &= 1;
                static const uint16_t al[3] = { SPAfhigh_, SPAflow_, SPAfgrab_ };
                SetSPA(o, al[r]);
            }
        }
    }
    chkhit(o, a0);
    if (o->SPA == SPAfheld_ || (o->SPA != SPAfight_ && !PFLAG(o, pfjoycon))) {      /* (held: always; in the ready stance or human: not) */
        int16_t d0 = (int16_t)(fight_xc + 0xA);
        if (o->facedir == 2) d0 = (int16_t)(d0 - 0x14);
        d0 = (int16_t)(d0 - o->Xpos);
        d0 = (int16_t)((uint16_t)d0 << 5);
        o->Xvel = (int16_t)(o->Xvel + d0);
    }
    int16_t d1 = (int16_t)((uint16_t)(int16_t)(fight_yc - o->Ypos) << 8);
    if (d1 >= 0x1000) d1 = 0x1000;
    if (d1 <= -0x1000) d1 = (int16_t)0xF000;
    o->Yvel = d1;
}

/* logic93.asm:assfwatch. A player watching the fight skates to a spot 80 px from it, a new one every second. */
void assfwatch(struct Team *tm, struct SortObj *o)
{
    (void)tm;
    if (!fight_mode()) return;
    if (PFLAG(o, pfalock)) return;
    if (PFLAG(o, pfjoycon)) return;
    int first = PFLAG(o, pfna);
    o->pflags &= (uint8_t)~(1 << pfna);
    if (first) o->temp1 = 0;
    o->temp1 = (int16_t)(o->temp1 - elapsed);
    if (o->temp1 < 0) {
        o->temp1 = (int16_t)(o->temp1 + 0x3C);
        int16_t dx = (int16_t)(o->Xpos - fight_xc), dy = (int16_t)(o->Ypos - fight_yc);
        uint16_t d2 = Sroot((uint32_t)((int32_t)dx * dx + (int32_t)dy * dy));
        if (d2 == 0) d2 = 1;
        int32_t x = (int32_t)dx * 0x50 / (int16_t)d2 + fight_xc;
        if (x >= 0x7E) x = 0x7E;
        if (x <= -0x7E) x = -0x7E;
        o->temp3 = (int16_t)x;
        o->temp4 = (int16_t)((int32_t)dy * 0x50 / (int16_t)d2 + fight_yc);
    }
    skateto(o->temp3, o->temp4, NULL, o);
    check4check(o);
}

/* logic93.asm:fightinput. A human fighter: the pad skates, C a high punch, B a low one, A a grab. d0 = the
 * direction bits, d1 = the new buttons. */
void fightinput(uint16_t d0, uint16_t d1, struct SortObj *o)
{
    if (o->temp3 < 0) return;
    if ((int16_t)g.PenCntDwn < 0) return;
    if (o->SPA == SPAfight_) return;
    uint16_t d2 = d0;
    if (!(d2 & 8)) playeracc((int16_t)(d2 & 7), o);
    int16_t t = (int16_t)(fight_xc + 0xC);
    if (o->facedir == 2) t = (int16_t)(t - 0x18);
    t = (int16_t)(t - o->Xpos);
    if ((int16_t)(o->Xvel ^ t) < 0) {
        int16_t m = t < 0 ? (int16_t)-t : t;
        o->Xvel = (int16_t)(o->Xvel - (int16_t)(((int32_t)m * o->Xvel) >> 4));
    }
    if (o->pflags2 & (1 << pf2aip)) return;
    o->pflags2 |= 1 << pf2aip;
    if (d1 & BUT_C) { SetSPA(o, SPAfhigh_); return; }
    if (d1 & BUT_B) { SetSPA(o, SPAflow_); return; }
    if (d1 & BUT_A) { SetSPA(o, SPAfgrab_); return; }
    o->pflags2 &= (uint8_t)~(1 << pf2aip);
}

/* hockey93.asm:SetInst. a3 (rating needed d0) against a2: both are set to fight when a3's fighting is at
 * least d0, a2's is 2 or more and a2's is at least $10 - 2 * the checks it has had. Then, when a3 was not
 * already fighting and the game has penalties, 1 time in 4 a skater of a3's team that is free is penalised
 * as the instigator. */
static void SetInst(uint16_t need, struct SortObj *a2, struct SortObj *a3)
{
    if (a3->fighting < need) return;
    if ((int8_t)a2->fighting < 2) return;
    struct Team *tm = team_struct((a2->pflags & (1 << pfteam)) != 0);
    int d1 = 0x10 - 2 * (int8_t)tm->pchecks[a2->pnum];
    if ((int8_t)d1 > (int8_t)a2->fighting) return;
    a2->pflags2 |= 1 << pf2fight;
    if (a3->pflags2 & (1 << pf2fight)) return;             /* a3 was already fighting */
    a3->pflags2 |= 1 << pf2fight;
    if (g.OptPen == 0) return;
    if (RULE(RULE_N4W_INSTIGATOR) == 2) return;           /* (rules: NOSE4Web's instigator minor, 2 never */
    if (RULE(RULE_N4W_INSTIGATOR) != 1 && (vdp_hv8() & 3) != 0) return;   /*  1 every fight) */
    if (FIX(FIX_INSTIGATOR)) { AddPenalty2(PenInstigator, a3); return; }   /* (FIX_INSTIGATOR: the instigator serves his own minor) */
    struct SortObj *p = sortobj((a3->pflags & (1 << pfteam)) ? 6 : 0);
    for (int i = 0; i < 6; i++, p++) {
        if (p == a3) continue;
        if (p->position <= 0) continue;
        if (p->pflags2 & (1 << pf2pen)) continue;
        if (p->pflags2 & (1 << pf2unav)) continue;
        AddPenalty2(PenInstigator, p);
        return;
    }
}

static void start_fight(struct SortObj *a2, struct SortObj *a3)   /* .sf: a3 against a2 */
{
    a3->impactp = a2->SCnum;
    AddPenalty2(PenFighting, a3);
    setd0player((uint16_t)a3->SCnum);
    assinsert(afight, a3);
    a3->attribute &= (uint16_t)~HI(3);
    int16_t d1 = (int16_t)0xFC00;
    if (a3->facedir != 2) { a3->attribute |= HI(3); d1 = (int16_t)-d1; }
    a3->Xvel = d1;
    a3->pflags2 |= (1 << pf2unav) | (1 << pf2aip) | (1 << pf2npc);
    a3->pflags &= (uint8_t)~(1 << pfalock);
    SetSPA(a3, SPAfight_);
}

/* hockey93.asm:checkfight. Two opposing players collided (a3 moving, a2 the other): when both are hit hard
 * enough (impact 10 and up), free to move, no penalty on them, no goalie, the clock running and the puck not on a
 * face off, SetInst decides whether they fight. */
/* NHL 92's SetInst (hockey.asm): a player in a shoulder check who starts a fight is the instigator: the first
 * available skater on his team (not him) gets the instigator's penalty */
static void inst92(struct SortObj *a3)
{
    if (RULE(RULE_N4W_INSTIGATOR) == 2) return;           /* (rules: NOSE4Web's instigator minor: never, */
    if (RULE(RULE_N4W_INSTIGATOR) != 1 && a3->SPA != SPAshoulderchkl && a3->SPA != SPAshoulderchkr) return;   /*  every fight: shoulder check or not) */
    if (FIX(FIX_INSTIGATOR)) { AddPenalty2(PenInstigator, a3); return; }   /* (FIX_INSTIGATOR) */
    struct SortObj *p = sortobj((a3->pflags & (1 << pfteam)) ? 6 : 0);
    for (int i = 0; i < 6; i++, p++) {
        if (p == a3) continue;
        if (p->position <= 0) continue;
        if (p->pflags2 & (1 << pf2pen)) continue;
        if (p->pflags2 & (1 << pf2unav)) continue;
        AddPenalty2(PenInstigator, p);
        return;
    }
}

int (*fight_cheat_hook)(void);

int fight_mode(void) { return rules[RULE_FIGHT] ? fight_style_of(fight_opt()) : 0; }   /* (the Fighting line: Hybrid, Off, NHL 93, NHL 92) */

/* RULE_N4W_FIGHT_LIMIT (the ROM's nose4webfightrules N4WFights): the fighting majors the penalty log has for player p */
static int fights_had(const struct SortObj *p)
{
    int n = 0;
    uint8_t team = (p->pflags & (1 << pfteam)) ? 0x80 : 0;
    for (int at = 0; at + 4 <= g.PenSumLength && at + 4 <= (int)sizeof g.PenSum; at += 4) {
        const uint8_t *e = g.PenSum + at;
        uint8_t pen = (uint8_t)(e[2] ^ team);
        if (pen & 0x80) continue;                          /* the other team's */
        if ((pen == PenFighting || pen == PenFighting2) && e[3] == (uint8_t)p->pnum) n++;
    }
    return n;
}

/* RULE_N4W_FIGHT_MOMENTUM (the ROM's N4WMomentum): the last fight's winner's team (1 home, 2 visitors, 0 none), the period and
 * the clock (seconds left) its 90 seconds end at. hockey.c's game start clears it (fight_momentum_clear) */
void fight_momentum_clear(void) { mom_team = 0; }
uint16_t fight_momentum(const struct SortObj *o, uint16_t d3)
{
    if (!mom_team || !RULE(RULE_N4W_FIGHT_MOMENTUM)) return d3;
    if ((int16_t)g.gsp != mom_gsp || (int16_t)g.gameclock <= mom_end) { mom_team = 0; return d3; }
    if (((o->pflags & (1 << pfteam)) ? 2 : 1) != mom_team) return d3;
    d3 = (uint16_t)(d3 + 5 * N4W(RULE_N4W_FIGHT_MOMENTUM, 0));
    return d3 > 0x1E ? 0x1E : d3;
}

static int fight_away(const struct SortObj *p)
{
    int job = p->asslist[p->assnum];
    return job == abench || job == aeben || job == apenalty || job == adopen || job == aepen;
}

void checkfight(struct SortObj *a2, struct SortObj *a3)
{
    int mode = fight_mode();                               /* (the setup menu's Fighting line Off: none this game) */
    if (!mode) return;                          /* 1 NHL 93's, 2 NHL 92's, 3 hybrid: either one */
    if ((a3->pflags2 & (1 << pf2pen)) || (a2->pflags2 & (1 << pf2pen))) return;
    if (g.gmode & (1 << gmhl)) return;
    if ((a3->pflags2 | a2->pflags2) & (1 << pf2unav)) return;   /* (no fight with a player out of play: one injured, those kept off a
                                                         * penalty shot; NHL 92's roll let an injured man on the ice get up and fight,
                                                         * Abdul 2026-12-14) */
    if ((g.BA_PS_flags & (HI(2) | HI(3))) || (g.gmode2 & HI(0))) return;   /* (no fight from a penalty shot's call to its end, nor in a
                                                         * shootout: a fight took the puck off its penalty shot job, so play never came
                                                         * back, Abdul 2026-12-14) */
    if (hold_skating() || hold_skate_pending() || hold_anthem_pending()) return;   /* (an extension's: the skate to the face off spots, the anthem
                                                         * before it: no play, so no fight from who bumps whom; "almost always at the start
                                                         * of the 2nd period a fight", Abdul 2026-11-30) */
    struct SortObj *puck = sortobj(puckscnum);
    if (puck->pflags2 & (1 << pf2fight)) return;
    if (puck->asslist[puck->assnum >> 0] == pfaceoff) return;
    if (fight_away(a3) || fight_away(a2)) return;          /* (NOSE4Web N46: no fight with a player going to or from the bench or the box,
                                                         * an injured one skating off among them; the ROM's fight mod .away) */
    if (RULE(RULE_N4W_FIGHT_LIMIT) && (fights_had(a3) >= RULE(RULE_N4W_FIGHT_LIMIT) || fights_had(a2) >= RULE(RULE_N4W_FIGHT_LIMIT)))
        return;                                            /* (rules: NOSE4Web's fights a game) */
    /* each game's own tests: 93's (hockey93.asm checkfight) no one knocked down (anim lock), no goalie, the clock
     * running; 92's (hockey.asm checkfight) only its positions test, the two positions ANDed (0: a goalie, and
     * 92's pairs such as centre and a defenceman): knocked down players, and the checks after the whistle that
     * checkcheck makes $100 each, start most of 92's fights */
    int ok93 = !PFLAG(a3, pfalock) && !PFLAG(a2, pfalock) && a3->position != 0 && a2->position != 0 && !(g.gmode & (1 << gmclock));
    int ok92 = (a3->position & a2->position) != 0;
    if (fight_cheat_hook && ok93 && fight_cheat_hook()) {  /* (debug: FIGHT was typed: this check starts one, whatever the hit) */
        a3->pflags2 |= 1 << pf2fight;
        a2->pflags2 |= 1 << pf2fight;
        if (mode != 1 && g.OptPen) { inst92(a3); inst92(a2); }
    } else {
        int fight = 0;
        if (mode != 2 && ok93 && a3->impact >= 10 && a2->impact >= 10) {   /* 93's: both hit hard, then the fight ratings against the checks so far */
            int16_t need = (int16_t)(0x28 - g.ChkCnt);
            if (need < 0) need = 0;
            need = (int16_t)((need >> 2) + 0xA);
            SetInst((uint16_t)need, a2, a3);
            SetInst((uint16_t)need, a3, a2);
            fight = (a3->pflags2 & (1 << pf2fight)) != 0;
        }
        /* 92's roll: the more aggressive the two and the harder the hit, the likelier. Hybrid: either way starts a
         * fight (Abdul 2026-12-08/11: 93's test, else 92's roll, each with its own game's tests) */
        if (!fight && mode != 1 && ok92) {
            uint16_t range = (uint16_t)((0x28 - (int8_t)a3->aggress - (int8_t)a2->aggress) << 7);
            uint16_t roll = (uint16_t)(randomd0(range) + 64);
            if (roll <= (uint16_t)(a3->impact + a2->impact)) {
                a3->pflags2 |= 1 << pf2fight;
                a2->pflags2 |= 1 << pf2fight;
                if (g.OptPen) { inst92(a3); if (RULE(RULE_N4W_INSTIGATOR) != 1) inst92(a2); }   /* (every fight: a3, who started it) */
                fight = 1;
            }
        }
        if (!fight) return;
    }
    g.ChkCnt = 0;
    for (int i = 0; i < 26; i++) { team_struct(0)->pchecks[i] = 0; team_struct(1)->pchecks[i] = 0; }
    g.Crowdlevel = (uint16_t)(g.Crowdlevel + 0x3E8);
    g.CwdExciteLvl = (uint16_t)(g.CwdExciteLvl + 0x23);
    g.sflags &= (uint16_t)~(HI(sfspdir) | HI(sfssdir));
    set_puck_carrier((uint16_t)a3->SCnum);
    g.yc1 = (uint16_t)(((int16_t)a3->Ypos + (int16_t)a2->Ypos) >> 1);
    fight_yc = (int16_t)g.yc1;
    fight_xc = (int16_t)(((int16_t)a3->Xpos + (int16_t)a2->Xpos) >> 1);
    g.sflags |= HI(sfslock);
    int16_t d1 = 2;
    if (a3->Xpos >= a2->Xpos) d1 ^= 7;
    a3->facedir = d1;
    a2->facedir = (int16_t)(d1 ^ 7);
    start_fight(a2, a3);
    start_fight(a3, a2);
    for (int i = 0; i < 12; i++) {
        struct SortObj *p = sortobj((uint16_t)i);
        if (p->pflags2 & (1 << pf2fight)) continue;
        if (p->position == 0) continue;
        if (p->pflags2 & (1 << pf2unav)) continue;
        assinsert(afwatch, p);
    }
    puck->pflags2 |= 1 << pf2fight;
    assinsert(pnothing, puck);
    ST_W(g.collflag);
}

/* RULE_FIGHT_RATINGS (with RULE_FIGHT): skater slot of team's fighting on NHL 93's scale, from his name (mods/fight/host/fightrate.c: NHLPA 93's
 * and NHL 96 PC's ratings, read from the player's files); his cartridge value (cart, even) otherwise, and always for a goalie */
int (*fight_rating_hook)(const char *name, int cart);

uint8_t fight_rating(uint16_t team, uint16_t slot, uint8_t cart)
{
    if (!fight_mode() || !rules[RULE_FIGHT_RATINGS] || !fight_rating_hook || team >= ROSTERS_MAX) return cart;
    const struct RosterTeam *T = rosters_team(team);
    if (slot < T->goalies || slot >= T->players || slot >= RS_ROSTER) return cart;
    const uint8_t *s = T->player[slot].name.s;
    size_t n = (size_t)(s[0] << 8 | s[1]);
    n = n >= 2 ? n - 2 : 0;
    if (n > RS_TEXT - 2) n = RS_TEXT - 2;
    char name[RS_TEXT];
    size_t k = 0;
    for (size_t i = 0; i < n && s[2 + i]; i++) name[k++] = (char)s[2 + i];
    name[k] = 0;
    int v = fight_rating_hook(name, cart);
    return v < 0 || v > 14 ? cart : (uint8_t)(v & 0xE);
}
