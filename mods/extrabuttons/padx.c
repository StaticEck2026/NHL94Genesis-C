/* Extra buttons (src/rules.h RULE_PAD_EXTRA): buttons a player can map beyond the Genesis pad's A, B, C and Start, each doing at once
 * what the cartridge does with a hold or a menu:
 *   PADX_GOALIE      take the goalie: what holding B does with manual goalie (logic94.asm doinput's goalie: label);
 *   PADX_GOALIE_MODE manual / auto goalie: the pause menu's Manual Goalie item for this pad (period94.asm ManualGoalieMenu's toggle);
 *   PADX_LINE_A..C   a line change to the line box's A, B or C line: what holding A (or the face off's box) and then A, B or C does
 *                    (logic94.asm SetLCmode, then lineinput's lcfound).
 * The host maps them (native/frontend.c) and sends them as part of the pad's word: bit 12 set and the extra's number in bits 8-11,
 * the X, Y, Z and Mode buttons' places, which the game's 3 button pad never reads. So every machine of a session plays the same
 * presses. The game takes a press once, as the pad's number goes from nothing (or another extra) to it; the last number each pad
 * had is this file's state, kept in every state (PADX_STATE_SIZE, native/rules.c). With the rule off nothing here runs (the
 * cartridge's game). */
#include "game.h"
#include "hal.h"
#include "rules.h"

#define PFLAG(o, b) ((o)->pflags & (1 << (b)))

static uint8_t last[4];                                   /* each pad's extra the last time doinput saw it (0: none) */

static uint16_t goaliemode(int16_t pad) { return pad ? g.goaliemode2 : g.goaliemode1; }

/* PADX_GOALIE: doinput's goalie: label, without the B hold. Not while he has the puck (B passes then), in the line box, a face off or
 * a fight, or with the goalie on auto (the game would switch off him again) */
static void take_goalie(int16_t d4, struct SortObj *o)
{
    if (o->position == 0 || goaliemode(d4) != 0 || g.holdreset != 0) return;
    if ((int16_t)puck_carrier() == o->SCnum) return;
    if ((o->pflags2 & 8) || (o->pflags2 & (1 << pf2fight)) || (g.sflags2 & HI(sf2faceoff))) return;
    int16_t gk = getGoalieSCnum(o->SCnum <= 5 ? 5 : 0xB);
    if (gk < 0 || PFLAG(sortobj(gk), pfjoycon)) return;
    if (d4 == 0) setc1player((uint16_t)gk); else setc2player((uint16_t)gk);
}

/* PADX_GOALIE_MODE: ManualGoalieMenu's toggle, for the pad that pressed it (the menu's is the pad that paused) */
static void goalie_mode(int16_t d4)
{
    if (g.OptNOP == 0) return;
    if (g.cont1team == g.cont2team) {                     /* both pads on one team: both modes */
        g.goaliemode2 ^= 1;
        g.goaliemode1 ^= 1;
    } else if (d4)
        g.goaliemode2 ^= 1;
    else
        g.goaliemode1 ^= 1;
}

/* PADX_LINE_A..C: the line box (SetLCmode: line changes on, the box free for his team) and its choice (lineinput's lcfound). A choice
 * the box does not have (C without a third line) leaves the box up, for A, B or C on the pad */
static void line_change(uint16_t choice, struct SortObj *o)
{
    if (g.OptLine != 0 || (o->pflags2 & (1 << pf2fight))) return;
    if (!(o->pflags2 & 8)) SetLCmode(o);
    if (!(o->pflags2 & 8)) return;                        /* (no box: line changes off now, or a teammate's is up) */
    struct Team *tm = loadTeamStruct(o, NULL);
    if (tm->tmflags & 1) {                                /* (lineinput: a box that was cancelled is drawn again) */
        tm->tmflags &= (uint8_t)~1;
        lcfound_close(tm);
        SetLCmode2(tm);
    }
    lcfound(choice, tm, o);
}

/* doinput's start: d4 the game's pad (0 pad 1, 2 pad 2; pads 3 and 4 come with joypuckcarrier 0 and 1, the four way play's swap) */
void padx_input(int16_t d4, struct SortObj *o)
{
    int pad = d4 == 0 ? ((int16_t)g.joypuckcarrier == 0 ? 2 : 0) : ((int16_t)g.joypuckcarrier == 1 ? 3 : 1);
    uint8_t x = (uint8_t)pad_extra(pad), was = last[pad];
    last[pad] = x;
    if (!x || x == was) return;
    switch (x) {
    case PADX_GOALIE: take_goalie(d4, o); break;
    case PADX_GOALIE_MODE: goalie_mode(d4); break;
    case PADX_LINE_A: case PADX_LINE_B: case PADX_LINE_C: line_change((uint16_t)(x - PADX_LINE_A), o); break;
    default: break;
    }
}

size_t padx_state_save(uint8_t *out)
{
    if (out) for (int k = 0; k < 4; k++) out[k] = last[k];
    return PADX_STATE_SIZE;
}

int padx_state_load(const uint8_t *in)
{
    for (int k = 0; k < 4; k++) if (in && in[k] >= PADX_COUNT) return -1;
    for (int k = 0; k < 4; k++) last[k] = in ? in[k] : 0;
    return 0;
}
