/* The CPU opponent row (RULE_CPU: Original, Sharp, Human-like; an extension may add Custom, whose choices are RULE_CPU_REACT ..
 * RULE_CPU_PAD): a computer team that decides better, through the cpu_ext hooks (src/rules.h). Only its decisions change: where it
 * skates, when it thinks, whether it shoots, passes, fakes, drops the puck back, checks, blocks, swings at a face off and when it
 * pulls its goalie. Each of those is done through the cartridge's own routines (skateto, CompShoot, dopass, Acheck, burst, the face
 * off's SPAs, the 95 moves' own), so the skating, the hits, the shots, the saves and the rules stay the game's. The one exception is
 * the pad player's rule values: Human-like gives the computer's man on the puck and its goalie the values the game gives a pad
 * player (src/collide.c PAD_RULES). The NHL 94 Genesis ROM's cpu mod plays Original and Human-like the same way (its Sharp was
 * dropped there: on the cartridge it was no better than Original).
 *
 * Original: nothing here runs (every hook answers the cartridge's). Human teams (a pad's team) always play the cartridge's computer
 * for their team-mates. Shootouts, penalty shots and highlights stay the cartridge's.
 *
 * What it reads of the play is the game's own RAM; its own state (habits, a fake to come) is CPU_STATE_SIZE bytes in every state
 * (native/rules.c). The bench (--cpu-bench T, --cpu-bench-seed N): both teams the computer's, a line of each period's numbers.
 *
 * The difficulty mod (mods/difficulty, RULE_DIFFICULTY): with this row Original, its step 1 and up (and Custom) play Human-like; its
 * step 9 and up pull the goalie 30 seconds earlier. */
#include "game.h"
#include "rom.h"
#include "hal.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "difficulty.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define PFLAG(o, b) ((o)->pflags & (1 << (b)))
#define HIB(w) ((int8_t)((uint16_t)(w) >> 8))
#define SET_LOB(f, b) ((f) = (int16_t)(((uint16_t)(f) & 0xFF00) | (uint8_t)(b)))
#define BUT_B 0x10

static int16_t puckx(void) { return (int16_t)g.puckx[0]; }
static int16_t pucky(void) { return (int16_t)g.pucky; }
static int16_t puckc(void) { return (int16_t)puck_carrier(); }
static int32_t sq(int v) { return (int32_t)v * v; }
static int dist(int dx, int dy) { return Sroot((uint32_t)(sq(dx) + sq(dy))); }
static int team_no(const struct SortObj *o) { return PFLAG(o, pfteam) ? 2 : 1; }
static int human_team(int t) { return t == (int)g.cont1team || t == (int)g.cont2team || t == (int)g.cont3team || t == (int)g.cont4team; }
static int16_t sgn(int v) { return (int16_t)(v < 0 ? -1 : v > 0); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- the settings ---- */

/* each choice, by level: Original, Sharp, Human-like (Custom: the A and B rules' bits) */
struct cs {
    uint8_t react;     /* 0 the cartridge's, 1 twice as fast, 2 a human's (2 to 4 frames) */
    uint8_t attack;    /* 1: takes the good shots (the open side, a goalie down or moving), fakes, drop passes when pressed */
    uint8_t defend;    /* 1: in the shot's lane and blocks (with Shot blocking on), leans to the lane you use (habits) */
    uint8_t faceoff;   /* 1: never jumps the drop; 2: and aimed back */
    uint8_t pull;      /* 1: pulls him down 1 or 2 late */
    uint8_t habits;    /* 1: reads how you attack */
    uint8_t pad;       /* 1: the pad player's rule values */
};
static const struct cs sharp = { 1, 1, 1, 1, 1, 0, 0 };
static const struct cs human = { 2, 1, 1, 2, 1, 1, 1 };
static struct cs custom;

static const struct cs *custom_now(void)
{
    custom.react = rules[RULE_CPU_REACT]; custom.attack = rules[RULE_CPU_ATTACK]; custom.defend = rules[RULE_CPU_DEFEND];
    custom.faceoff = rules[RULE_CPU_FACEOFF]; custom.pull = rules[RULE_CPU_PULL]; custom.habits = rules[RULE_CPU_HABITS];
    custom.pad = rules[RULE_CPU_PAD];
    return &custom;
}
static const struct cs *level(void)
{
    switch (rules[RULE_CPU]) {
    case 1: return &sharp;
    case 2: return &human;
    case 3: return custom_now();
    default: return (rules[RULE_DIFFICULTY] || rules[RULE_DF_AUTO]) && df_step() >= 1 ? &human : NULL;   /* (the difficulty mod's step 1 and up, Custom too: Human-like) */
    }
}
/* the settings for team t's computer players (1 or 2): NULL when the cartridge's play (Original, a human team, a special time) */
int cpu_bench_team, cpu_bench_seed;                                      /* the bench (--cpu-bench T): 1 or 2 the one team that plays the row's level, 3 both */
static const struct cs *for_team(int t)
{
    const struct cs *s = level();
    if (!s || human_team(t)) return NULL;
    if (cpu_bench_team && !(cpu_bench_team & t)) return NULL;
    if ((g.gmode2 & HI(0)) || (g.BA_PS_flags & HI(2)) || (g.gmode & (1 << gmhl))) return NULL;   /* (shootout, penalty shot, highlight) */
    return s;
}
static const struct cs *S(const struct SortObj *o) { return for_team(team_no(o)); }

/* ---- the rink as the team sees it ---- */

/* the y of the goal line o attacks (pfgoal: up, +) and the one he defends */
static int16_t attack_line(const struct SortObj *o) { return PFLAG(o, pfgoal) ? 0x108 : -0x108; }
static int16_t up(const struct SortObj *o, int16_t y) { return PFLAG(o, pfgoal) ? y : (int16_t)-y; }   /* y toward his attack */
static struct SortObj *goalie_of(int team_sc) { struct SortObj *a = sortobj(team_sc); for (int i = 0; i < 6; i++, a++) if (a->position == 0) return a; return NULL; }
static struct SortObj *their_goalie(const struct SortObj *o) { return goalie_of(o->SCnum >= 6 ? 0 : 6); }
static struct SortObj *mates(const struct SortObj *o) { return sortobj(o->SCnum >= 6 ? 6 : 0); }
static struct SortObj *foes(const struct SortObj *o) { return sortobj(o->SCnum >= 6 ? 0 : 6); }
static int skater_ok(const struct SortObj *a) { return a->position > 0 && !(a->pflags2 & 4) && !PFLAG(a, pfalock); }

/* the nearest opponent skater to (x, y), its distance */
static int nearest_foe(const struct SortObj *o, int x, int y)
{
    int best = 0x7FFF;
    const struct SortObj *a = foes(o);
    for (int i = 0; i < 6; i++, a++) {
        if (a->position < 0) continue;
        int d = dist(a->Xpos - x, a->Ypos - y);
        if (d < best) best = d;
    }
    return best;
}
/* a lane from (x, y) to (tx, ty) with no opponent (the goalie counted with gk) within w of it, between the two */
static int lane_clear(const struct SortObj *o, int x, int y, int tx, int ty, int w, int gk)
{
    int dx = tx - x, dy = ty - y, len2 = dx * dx + dy * dy;
    if (len2 == 0) return 1;
    const struct SortObj *a = foes(o);
    for (int i = 0; i < 6; i++, a++) {
        if (a->position < 0 || (!gk && a->position == 0)) continue;
        int ax = a->Xpos - x, ay = a->Ypos - y;
        int32_t t = (int32_t)ax * dx + (int32_t)ay * dy;
        if (t <= 0 || t >= len2) continue;
        int32_t cross = (int32_t)ax * dy - (int32_t)ay * dx;
        if ((int64_t)cross * cross < (int64_t)w * w * len2) return 0;
    }
    return 1;
}

/* ---- your habits (the human team's shots and goals, by lane) ---- */

#define CPU_HAB_LANES 3
static struct {
    uint8_t shots[2][CPU_HAB_LANES], goals[2][CPU_HAB_LANES], cross[2];
    uint8_t last_lane, last_team, last_score[2], shot_on, carrier, cross_t, fake_sc;   /* (fake_sc: a fake to come, SCnum + 1) */
    int8_t carrier_side;
} H;
static int lane_of(int x) { return x < -0x18 ? 0 : x > 0x18 ? 2 : 1; }

/* the lane team t (0 / 1) uses most, or -1 with too little to go on */
static int fav_lane(int t)
{
    int best = -1, bv = 0, tot = 0;
    for (int l = 0; l < CPU_HAB_LANES; l++) {
        int v = H.shots[t][l] + 3 * H.goals[t][l];
        tot += v;
        if (v > bv) { bv = v; best = l; }
    }
    return tot >= 4 && bv * 2 > tot ? best : -1;
}
/* the habits read for the computer team facing team t's (1 / 2) attack: on when its settings have them */
static int reads_habits(int computer_team) { const struct cs *s = for_team(computer_team); return s && s->habits; }

static void habits_frame(void)
{
    if (g.gsp == 0 && g.teams[0].tmscore == 0 && g.teams[1].tmscore == 0 && g.teams[0].tmshots == 0 && g.teams[1].tmshots == 0) {
        uint8_t keep = H.fake_sc;
        memset(&H, 0, sizeof H);                          /* (a new game: nothing known) */
        H.fake_sc = keep;
        return;
    }
    int pc = puckc();
    if (pc >= 0 && pc < 12) {                             /* a carrier crossing the slot: the cross-crease play */
        const struct SortObj *c = sortobj(pc);
        int8_t side = (int8_t)sgn(c->Xpos);
        int deep = abs(c->Ypos) > 0xB0;
        if (H.carrier == pc + 1 && side && H.carrier_side && side != H.carrier_side && deep && human_team(team_no(c))) H.cross_t = 40;
        H.carrier = (uint8_t)(pc + 1);
        if (side) H.carrier_side = side;
    }
    if (H.cross_t) H.cross_t--;
    int on = (g.sflags2 & HI(sf2shot)) != 0;
    if (on && !H.shot_on && (int16_t)g.shotplayer >= 0 && (int16_t)g.shotplayer < 12) {   /* a new shot */
        const struct SortObj *s = sortobj((int16_t)g.shotplayer);
        int t = PFLAG(s, pfteam) ? 1 : 0;
        if (human_team(t + 1)) {
            H.last_lane = (uint8_t)lane_of(puckx());
            H.last_team = (uint8_t)(t + 1);
            if (H.shots[t][H.last_lane] < 200) H.shots[t][H.last_lane]++;
            if (H.cross_t && H.cross[t] < 200) H.cross[t]++;
        }
    }
    H.shot_on = (uint8_t)on;
    for (int t = 0; t < 2; t++) {
        uint8_t sc = (uint8_t)g.teams[t].tmscore;
        if (sc > H.last_score[t] && H.last_team == t + 1 && human_team(t + 1) && H.goals[t][H.last_lane] < 200) H.goals[t][H.last_lane]++;
        H.last_score[t] = sc;
    }
}

/* ---- the hooks ---- */

/* the bench: both teams the computer's, each period made BENCH_SECONDS long, a line of the score and shots as each period ends */
#define BENCH_SECONDS 300
static void bench_frame(void)
{
    static int last_clock = -1, seeded;
    if (!seeded) { seeded = 1; g.seed ^= (uint32_t)cpu_bench_seed * 0x9E3779B1u; }   /* (each bench game its own dice) */
    g.cont1team = g.cont2team = 0;
    g.c1playernum = g.c2playernum = 0xFFFF;
    if (g.gmode & (1 << gmhl)) return;                    /* (another game's highlight) */
    const struct Team *t0 = team_struct(0), *t1 = team_struct(1);
    int clock = (int16_t)g.gameclock;
    if (clock == 30 && last_clock != 30 && last_clock != 31) g.gameclock = BENCH_SECONDS;   /* (a period's start: the secret 30 seconds made longer) */
    if (clock == 0 && last_clock > 0)
        printf("cpu-bench period %d: score %d-%d shots %d-%d faceoffs %d-%d checks %d-%d passes %d/%d-%d/%d\n", (int16_t)g.gsp + 1,
               (int16_t)t0->tmscore, (int16_t)t1->tmscore, (int16_t)t0->tmshots, (int16_t)t1->tmshots, (int16_t)t0->tmfowon, (int16_t)t1->tmfowon,
               (int16_t)t0->tmchecks, (int16_t)t1->tmchecks, (int16_t)t0->tmpasscomp, (int16_t)t0->tmpasses, (int16_t)t1->tmpasscomp,
               (int16_t)t1->tmpasses), fflush(stdout);
    static int ot_score = -1;                             /* (overtime: a line at its goal, which ends the game with no period end) */
    int sc = (int16_t)t0->tmscore << 8 | (int16_t)t1->tmscore;
    if (g.gsp == 3 && ot_score >= 0 && sc != ot_score)
        printf("cpu-bench overtime: score %d-%d shots %d-%d\n", (int16_t)t0->tmscore, (int16_t)t1->tmscore, (int16_t)t0->tmshots, (int16_t)t1->tmshots), fflush(stdout);
    ot_score = g.gsp == 3 ? sc : -1;
    last_clock = (int16_t)g.gameclock;
}

static void cpu_frame(void)
{
    if (cpu_bench_team) bench_frame();
    if (!level()) return;
    habits_frame();
}

/* a decision's wait: the cartridge's v (7 to 15 frames from awareness; the goalie's 0 to 3) */
static int cpu_reload(const struct SortObj *o, int v)
{
    const struct cs *s = S(o);
    if (!s) return v;
    if (o->position == 0) return v;                   /* (the goalie: the cartridge's, 0 to 3 frames already) */
    if (s->react == 1) return v / 2 > 2 ? v / 2 : 2;
    if (s->react == 2) return clampi(2 + (v - 7) / 4, 2, 4);   /* (the rating's spread kept: 2 to 4) */
    return v;
}
static int cpu_steer(const struct SortObj *o)
{
    const struct cs *s = S(o);
    if (!s || !s->react) return 0xC;
    return s->react == 1 ? 6 : 3;
}

/* the quality of a shot from (x, y) by o now: 0 none, more the better */
static int shot_quality(const struct SortObj *o, int x, int y)
{
    int line = attack_line(o), dy = abs(line - y), dx = abs(x);
    if (up(o, (int16_t)y) < BL(0x58) || up(o, (int16_t)y) >= 0x104) return 0;   /* (out of the zone, or behind the line) */
    int d = dist(dx, dy);
    if (d > 0xC0) return 0;
    if (dx > dy + 0x20) return 0;                         /* (no angle) */
    int q = 0xC0 - d;
    const struct SortObj *gk = their_goalie(o);
    if (!gk) return q + 0x80;                             /* (an empty net) */
    if (gk->pflags2 & 2) q += 0x50;                       /* (he is down, in a save) */
    /* how far he is off the line from the puck to the net's middle, at his depth */
    int gy = abs(line - gk->Ypos);
    int on_line = dy ? x * gy / dy : 0;                   /* (the line's x at his depth, from the net's middle) */
    int off = abs(gk->Xpos - on_line);
    q += off * 3;
    int vx = HIB(gk->Xvel);
    if (abs(vx) >= 2) q += 0x18;                          /* (moving across) */
    if (!lane_clear(o, x, y, sgn(on_line - gk->Xpos) * 0x10, line, 6, 0)) q -= 0x50;   /* (a defender in the way) */
    return q;
}

/* a drop pass for o, pressed: an open team-mate trailing him, near, the lane clear (NULL none) */
static struct SortObj *trailer(const struct SortObj *o)
{
    struct SortObj *q = mates(o), *best = NULL;
    int bd = 0x7FFF;
    for (int i = 0; i < 6; i++, q++) {
        if (q == o || !skater_ok(q) || q->asslist[q->assnum] == apassrec) continue;
        if (up(o, q->Ypos) > up(o, o->Ypos) - 0x10) continue;   /* (behind him) */
        int d = dist(q->Xpos - puckx(), q->Ypos - pucky());
        if (d < 0x18 || d > 0x50 || nearest_foe(o, q->Xpos, q->Ypos) < 0x20) continue;
        if (!lane_clear(o, puckx(), pucky(), q->Xpos, q->Ypos, 0x0C, 1)) continue;
        if (d < bd) { bd = d; best = q; }
    }
    return best;
}

/* the carrier: a good shot taken at once (the cartridge's own dice the rest of the time), a fake now and then when the rules have
 * one, a drop pass when pressed with no shot and the rules have one; else the cartridge's own look (the bench: picking passes or
 * routes of its own gave the puck away more than the cartridge does) */
static int cpu_carrier(struct SortObj *o)
{
    const struct cs *s = S(o);
    if (!s || !s->attack || o->position == 0) return -1;
    int x = puckx(), y = pucky();
    int sq_ = shot_quality(o, x, y);
    int threat = g.threat;
    struct SortObj *q;
    if (threat && sq_ < 0x40 && RULE(RULE_DROPPASS) && (q = trailer(o)) != NULL) {
        g.passdir = vtoa((int16_t)(q->Xpos - x), (int16_t)(q->Ypos - y));
        if (RULE(RULE_DROPPASS) == 1) moves_shared()->flags |= 2;   /* (95G's drop pass: dopass plays it) */
        else if (moves_pass_lane(o, q)) pass_cpu_drop(q);   /* (95 PC's: dopass ScatterPasses to him) */
        dopass(o);
        assexit(o);
        return 1;
    }
    int need = threat ? 0x50 : 0x70;                     /* (a very good chance) */
    if (sq_ >= need || (sq_ > 0 && (o->pflags3 & (1 << pf3break)) && up(o, (int16_t)y) > 0xA0)) {
        const struct SortObj *gk = their_goalie(o);
        int faking = RULE(RULE_FAKESHOT) && gk && !(gk->pflags2 & 2) && !threat && sq_ < 0x90
                     && abs(attack_line(o) - y) < 0x70 && randomd0(3) == 0;
        if (faking && RULE(RULE_FAKESHOT) == 1) moves_shared()->flags |= 1;   /* (95G's: the wind up that does not go) */
        else if (faking) H.fake_sc = (uint8_t)(o->SCnum + 1);   /* (95 PC's: B early in the wind up, assshoot) */
        CompShoot(o);
        return 1;
    }
    return -1;
}

/* the wind up: 95 PC's fake (B before its fifth frame) when one was chosen */
static int cpu_shooting(struct SortObj *o)
{
    if (H.fake_sc != o->SCnum + 1) return 0;
    if (o->SPA != SPAshotf && o->SPA != SPAshotb) return 0;
    if ((int16_t)o->SPAnum < 8) return 0;                 /* (a few frames into it, as a pad's press would be) */
    H.fake_sc = 0;
    return moves_fake_pc(BUT_B, o);
}

/* a defender's 95 PC block (Shot blocking: NHL 95 PC's), every time canblockshot finds one, not on TryBlockShot's dice; checks
 * stay the cartridge's (the bench: checking more or chasing ahead of the carrier let in more) */
static int cpu_check(struct SortObj *o)
{
    const struct cs *s = S(o);
    if (!s || !s->defend) return -1;
    if (RULE(RULE_SHOTBLOCK) == 1 && moves_block_now(o)) return 1;
    return -1;
}

/* a defender's spot: in the shot's lane while the carrier winds up, and toward the lane you use */
static int cpu_defend_to(const struct SortObj *o, int16_t *x, int16_t *y)
{
    const struct cs *s = S(o);
    if (!s || !s->defend) return 0;
    int pc = puckc(), changed = 0;
    if (pc >= 0 && (g.sflags & HI(sfssdir)) && RULE(RULE_SHOTBLOCK) && (o->position == 1 || o->position == 2)) {
        const struct SortObj *c = sortobj(pc);
        if ((c->pflags ^ o->pflags) & (1 << pfteam)) {
            int own = -attack_line(o);
            int lx = c->Xpos + (0 - c->Xpos) / 3, ly = c->Ypos + (own - c->Ypos) / 3;
            if (dist(lx - o->Xpos, ly - o->Ypos) < 0x50) { *x = (int16_t)lx; *y = (int16_t)ly; changed = 1; }
        }
    }
    int other = 3 - team_no(o);
    if (!changed && s->habits && human_team(other) && reads_habits(team_no(o))) {
        int l = fav_lane(other - 1);
        if (l >= 0 && l != 1 && (o->position == 3 || o->position == 1 || o->position == 2)) {
            int shift = (l == 0 ? -0x10 : 0x10);
            *x = (int16_t)clampi(*x + shift, -0x70, 0x70);
            changed = 1;
        }
    }
    return changed;
}

/* the face off: the cartridge's swing (its stance until 16 frames are left, then the swing, its stick on its last frame at the
 * drop), without its one time in eight that he jumps the drop; Timed and aimed also aims it, as a pad's direction does, back to a
 * defenceman */
static int cpu_faceoff(struct SortObj *o)
{
    const struct cs *s = S(o);
    if (!s || !s->faceoff) return -1;
    o->pflags2 |= 1 << pf2aip;
    o->pflags2 |= 2;
    SetSPA(o, (uint16_t)sortobj(puckscnum)->temp1 > 0x10 ? SPAfaceoffr : SPAfaceoff);
    if (s->faceoff >= 2) {
        const struct SortObj *q = mates(o), *d = NULL;
        for (int i = 0; i < 6; i++, q++) if ((q->position == 1 || q->position == 2) && (!d || abs(q->Xpos - puckx()) < abs(d->Xpos - puckx()))) d = q;
        int dx = d ? d->Xpos - puckx() : 0, dy = d ? d->Ypos - pucky() : -attack_line(o);
        uint16_t dir = vtoa((int16_t)dx, (int16_t)dy);
        if (dir < 8) { if (PFLAG(o, pfgoal)) g.fodir2 = dir; else g.fodir1 = dir; }
    }
    return 1;
}

/* the goalie pulled: 2 down with 90 seconds left or 1 down with 60, the play in the attack half (the cartridge: 2 down, 60) */
static int cpu_pull(int16_t y, struct Team *a1, struct Team *a2)
{
    int t = a2 == team_struct(0) ? 1 : 2;
    const struct cs *s = for_team(t);
    if (!s || !s->pull) return -1;
    if (g.gsp != 2) return 0;
    int behind = (int16_t)(a1->tmscore - a2->tmscore);
    int left = (int16_t)g.gameclock;
    if (!((behind == 1 && left <= df_pull_time(0x3C)) || (behind == 2 && left <= df_pull_time(0x5A)))) return 0;   /* (the difficulty mod's step 9 and up: 30 seconds earlier) */
    const struct SortObj *a0 = sortobj_at(a2->tmsort);
    if (!PFLAG(a0, pfgoal)) y = (int16_t)-y;
    return y >= 0;
}

/* the pad player's rule values for the computer's man on the puck (or going for it) and its goalie */
static int cpu_padlike(const struct SortObj *o)
{
    if (PFLAG(o, pfjoycon) || o->SCnum >= 12) return 0;
    const struct cs *s = S(o);
    if (!s || !s->pad) return 0;
    if (o->position == 0) return 1;
    uint16_t a = o->asslist[o->assnum];
    return a == apuckc || a == anearest || a == achkpuckc || a == abreakaway || a == ashoot;
}

static const struct cpu_ext hooks = { cpu_frame, cpu_reload, cpu_steer, cpu_carrier, cpu_shooting,
                                      cpu_check, cpu_defend_to, cpu_faceoff, cpu_pull, cpu_padlike };
const struct cpu_ext *const cpu_ext = &hooks;



/* ---- the state ---- */

size_t cpu_state_save(uint8_t *out)
{
    uint8_t *p = out;
    for (int t = 0; t < 2; t++) for (int l = 0; l < CPU_HAB_LANES; l++) { *p++ = H.shots[t][l]; *p++ = H.goals[t][l]; }
    *p++ = H.cross[0]; *p++ = H.cross[1];
    *p++ = H.last_lane; *p++ = H.last_team; *p++ = H.last_score[0]; *p++ = H.last_score[1];
    *p++ = H.shot_on; *p++ = H.carrier; *p++ = H.cross_t; *p++ = H.fake_sc; *p++ = (uint8_t)H.carrier_side;
    while (p < out + CPU_STATE_SIZE) *p++ = 0;
    return CPU_STATE_SIZE;
}
void cpu_state_load(const uint8_t *in)
{
    memset(&H, 0, sizeof H);
    if (!in) return;
    const uint8_t *p = in;
    for (int t = 0; t < 2; t++) for (int l = 0; l < CPU_HAB_LANES; l++) { H.shots[t][l] = *p++; H.goals[t][l] = *p++; }
    H.cross[0] = *p++; H.cross[1] = *p++;
    H.last_lane = *p++; H.last_team = *p++; H.last_score[0] = *p++; H.last_score[1] = *p++;
    H.shot_on = *p++; H.carrier = *p++; H.cross_t = *p++; H.fake_sc = *p++; H.carrier_side = (int8_t)*p++;
}
