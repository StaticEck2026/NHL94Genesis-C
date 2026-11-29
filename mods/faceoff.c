/* RULE_FACEOFF: NHL 95 PC's face off (its puckcarrier.asm assfaceoffpl 4D528, input.asm faceoffinput 4FF0D, linechange.asm Endfaceoff
 * 4DA7B), in place of the cartridge's (src/logic.c assfaceoffpl, faceoffinput, Endfaceoff), line for line.
 *
 * assfaceoffpl: on taking the assignment the centre stands in the stance (frame 16Ch, 364, facing 0, else 167h, 359; SPA 0) and temp5
 * gets his wait: 28h, or 14h + randomd0(0Ah) for team 1 (pflags bit 6). Each pass his stick's place goes to his fofdata2 record from
 * his frame (361 / 366: 2; 362 / 367: 3; any other 1; 3 more with handed 0), as the cartridge's does from SPAnum. A computer centre
 * then (while no animation is on: pflags2 bit 1, which updateanim clears at SPA 0) counts temp5 down and plays SPAfaceoffr when it runs
 * out; once it has, he swings when the puck's temp1 (the drop's countdown) is 10h or less (unsigned), or 1 in 8 earlier
 * (randomd0(8) 0), else plays SPAfaceoffr again. A swing with temp1 under 11h is SPAfaceoff and locks him (pflags bit 5, pfalock): his
 * assignment returns at once until it ends, so his record keeps the stick where it was when he started it (360's 1); one from 11h
 * up is SPAfaceoffpoke, not locked, whose 362 / 367 is his record's 3. faceoffinput, for a player's centre: the pull's direction to
 * fodir1 / fodir2; then, with no animation on, button B swings the same way (temp5 -1), else temp5 counts down to his SPAfaceoffr.
 * Endfaceoff: the odds are 10h less the first record's ftab plus the second's (and the PC's away centre's Faceoffs rating less the
 * home centre's: the cartridge's players have none, so 0); randomd0(21h) below them (signed) gives the second man the puck. The
 * winner's direction (bit 0Bh of his record's attribute: fodir2 and -800h, else fodir1 and 800h): a pushed one 3 times in 4
 * (randomd0(4) not 0), else one of the 5 around direction 0 (randomd0(5) - 2), turned around when the y push is negative; then the
 * cartridge's velocity, lift and pucknorm.
 *
 * The animations and the stance are mod frames (mods/anims.c MA_FO, MA_FOR, MA_FOPOKE) of the PC's pictures 359-368, which stand for
 * the cartridge's own face off frames when the host has no PC files. Every value here is the game's RAM (the centre's temp1, temp5,
 * frame, SPA; the records), so states, replays and online play keep it.
 *
 * Not the PC's, and why: the Faceoffs rating (none in the cartridge's rosters: 0); lasttouch, the PC's own last-touch word set to the
 * winner (the cartridge has none; its goals and offsides go by its own tmtouch); the referee's assignment and refXvel at the drop (the referee in play is mods/referee.c's); with
 * RULE_HOLD's skate to the spots the stance and its wait start when the skate is over (the PC sets them as the assignment starts,
 * where it has no such skate: temp1 1 once taken). */
#include "game.h"
#include "rom.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "anims.h"

#define PFL(o, b) (((o)->pflags >> (b)) & 1)
#define BUT_B 0x10                                      /* (src/logic.c's: the PC's button 10h too) */

static const uint8_t ftab[6] = { 0, 8, 16, 0, 8, 16 };  /* (Endfaceoff_ftab_m1: the cartridge's Endfaceoff .ftab too) */

/* the swing: SPAfaceoff, locked, under 11h on the drop's countdown; SPAfaceoffpoke from 11h */
static void swing(struct SortObj *o)
{
    o->temp5 = -1;
    if ((int16_t)sortobj(puckscnum)->temp1 < 0x11) {
        o->pflags |= 1 << pfalock;
        SetSPA(o, MA_SPA(MA_FO));
    } else SetSPA(o, MA_SPA(MA_FOPOKE));
}

int faceoff_pc_pl(struct SortObj *o)
{
    if (!RULE(RULE_FACEOFF)) return 0;
    if (PFL(o, pfalock)) return 1;
    if (!(g.sflags2 & HI(sf2faceoff))) {
        o->nopuck[0] = 0x14;
        assexit(o);
        return 1;
    }
    if (PFL(o, pfna)) {
        o->pflags &= (uint8_t)~(1 << pfna);
        o->temp1 = 0;
    }
    if (o->temp1 == 0 && !hold_skating()) {               /* (the stance: the PC's at the assignment's start) */
        o->temp1 = 1;
        o->frame = ma_fo_frame(o->facedir != 0 ? 359 : 364);
        SetSPA(o, 0);
        o->temp5 = PFL(o, pfteam) ? (int16_t)(randomd0(0xA) + 0x14) : 0x28;
    }
    struct FoMan *fof = &g.fomen[PFL(o, pfteam) ? 1 : 0];
    int pc = mod_frame_pc(o->frame);
    PCS(PCS_FACEOFF, -1, o->frame, o->SPAcnt, PFL(o, pfteam));   /* (the stick's clack at 362 / 367 on SPAcnt 7: sfx 9Eh / 9Fh, native/pcsfx.c) */
    uint16_t d0 = pc == 361 || pc == 366 ? 2 : pc == 362 || pc == 367 ? 3 : 1;
    if (o->handed[0] == 0) d0 += 3;
    fof->frame = d0;
    if (hold_skating()) return 1;                         /* (RULE_HOLD: he skates to the dot first, as the cartridge's) */
    if (PFL(o, pfjoycon)) return 1;
    if (o->pflags2 & (1 << pf2aip)) return 1;
    o->pflags2 |= 1 << pf2aip;
    uint16_t pt = (uint16_t)sortobj(puckscnum)->temp1;
    if (o->temp5 < 0 && (pt <= 0x10 || randomd0(8) == 0)) { swing(o); return 1; }
    o->temp5 = (int16_t)(o->temp5 - 1);
    if (o->temp5 >= 0) return 1;
    SetSPA(o, MA_SPA(MA_FOR));
    return 1;
}

int faceoff_pc_input(uint16_t d1, struct SortObj *o)
{
    if (!RULE(RULE_FACEOFF)) return 0;
    if (o->pflags2 & (1 << pf2aip)) return 1;
    if (o->temp1 == 0 && !PFL(o, pfna)) return 1;         /* (RULE_HOLD: his stance is not taken yet) */
    if (d1 & BUT_B) {
        o->pflags2 |= 1 << pf2aip;
        swing(o);
        return 1;
    }
    o->temp5 = (int16_t)(o->temp5 - 1);
    if (o->temp5 >= 0) return 1;
    SetSPA(o, MA_SPA(MA_FOR));
    return 1;
}

int faceoff_pc_drop(struct SortObj *puck)
{
    if (!RULE(RULE_FACEOFF)) return 0;
    int16_t d2 = (int16_t)(0x10 - ftab[(int16_t)g.fomen[0].frame - 1] + ftab[(int16_t)g.fomen[1].frame - 1]);
    const struct FoMan *w = (int16_t)randomd0(0x21) < d2 ? &g.fomen[1] : &g.fomen[0];
    uint16_t d3 = g.fodir1;
    int16_t d4 = 0x800;
    if (w->attribute & 0x800) { d3 = g.fodir2; d4 = -0x800; }
    uint16_t d0 = d3;
    int random = 1;
    if (!(d0 & 8)) {
        d0 &= 7;
        if (randomd0(4) != 0) random = 0;
    }
    if (random) {
        d0 = (uint16_t)((randomd0(5) - 2) & 7);
        if (d4 < 0) d0 ^= 4;
    }
    const uint8_t *dt = rom_ptr(SYM_dirtab);
    puck->Xvel = (int16_t)((int16_t)rd16(dt + d0 * 4) << 5);
    puck->Yvel = (int16_t)((int16_t)((int16_t)rd16(dt + d0 * 4 + 2) << 5) + d4);
    puck->Zvel = (int16_t)randomd0(0x800);
    g.puckz[0] = 0;
    puck->pflags &= (uint8_t)~(1 << pfnc);
    assreplace(pnorm, puck);
    return 1;
}
