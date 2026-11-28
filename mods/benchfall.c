/* RULE_BENCHFALL: a check over the boards at a bench (SPAbenchcheckr / SPAbenchcheckl), the cartridge's (0) or NHL 95 PC's (1), or
 * either by the game's own random numbers at each fall (2: randomd0(2), 1 the PC's).
 *
 * NHL 95 PC's, line for line: its frames.asm SPAbenchcheckr / SPAbenchcheckl (direction 0 and 1 the .0 list, 2 and 3 .2, 4 and 5
 * .4, 6 and 7 .6: the hit, then over the boards, each 10, the last held 40), played as updateanim (hockey.asm, findpc .5-.7) plays
 * them; when the last one runs out, the same updateanim (SPAnum 0, pfalock and pf2aip off) stops him (Yvel, Xvel 0), puts him at
 * x -0A0h behind the bench boards, facing 2, locks him (pfalock) and sets SPAwallright: he hops back over the boards, then plays on.
 * The cartridge's plays its own flip into the boards (9 frames of 6), lies on the ice for 80 and gets up there.
 *
 * Here the PC's lists are in the cartridge's format with its times; each picture stands for the cartridge's flip frame at the same
 * part of its flip, the last held one its last (its art when the host has no PC files; native/pcspr.c draws the PC's picture by the list's entry). -0A0h on
 * the PC's rink is -88h on the cartridge's (mods/pccoord.h), where the cartridge holds him through the fall. The choice is
 * pflags3 bit 7 (unused by the cartridge), set when the fall starts: the game's RAM, so states, replays and online play keep it.
 *
 * Not the PC's, and why: the cartridge's FallDown (src/) picks which hits are bench falls: at its benches (left, y within 59h)
 * and also at the right boards by the penalty box (y within 38h), where the PC's FallDown (bodycheck.asm) makes them only at the
 * left, y -54h to -0Bh and 27h to 74h. A fall at the right is the PC's mirrored there: x 88h, facing 6. pf3fall, the cartridge's
 * hold at the boards, is cleared with the move (the PC's holds by the SPA, which SPAwallright ends). */
#include "game.h"
#include "rom.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "pccoord.h"
#include <string.h>
#include <stdlib.h>

#define PF3PC 0x80                                        /* (pflags3 bit 7: this fall is the PC's) */
#define TAB 256

/* frames.asm's lists: SPAbenchcheckr .0 .2 .4 .6, then SPAbenchcheckl's (picture, time; the last time negative) */
static const int16_t pc_list[2][4][10] = {
    { { 944, 10, 876, 10, 877, 10, 878, 10, 879, -40 }, { 947, 10, 968, 10, 969, 10, 970, -40 },
      { 951, 10, 960, 10, 961, 10, 962, 10, 963, -40 }, { 955, 10, 956, 10, 957, 10, 958, 10, 959, -40 } },
    { { 946, 10, 880, 10, 881, 10, 882, 10, 883, -40 }, { 949, 10, 884, 10, 885, 10, 886, 10, 887, -40 },
      { 952, 10, 964, 10, 965, 10, 966, 10, 967, -40 }, { 953, 10, 971, 10, 972, 10, 973, -40 } },
};
static uint8_t tab[2][TAB];

static void put(uint8_t *t, int at, int v) { t[at] = (uint8_t)((uint16_t)v >> 8); t[at + 1] = (uint8_t)v; }
static int len(const int16_t *s) { int n = 0; while (n < 5 && s[2 * n + 1] >= 0) n++; return n + 1; }

const int16_t *benchfall_pc_list(int left, int d) { return pc_list[left ? 1 : 0][(d & 7) >> 1]; }

static void init(void)
{
    static int done;
    if (done) return;
    done = 1;
    for (int s = 0; s < 2; s++) {
        uint8_t *t = tab[s];
        const uint8_t *c = rom_ptr(SYM_SPAlist + (s ? SPAbenchcheckl : SPAbenchcheckr));
        memset(t, 0, TAB);
        int at = 0x12;
        for (int d = 0; d < 8; d++) {
            const uint8_t *l = c + (int16_t)rd16(c + d * 2);
            int nf = 0;                                   /* (the cartridge's flip: its pairs before the lying on the ice) */
            while (nf < 16 && !((rd16(l + 4 * nf) & 0x7FF) >= SPFfallback && (rd16(l + 4 * nf) & 0x7FF) < SPFduck + 8) && (int16_t)rd16(l + 4 * nf + 2) >= 0) nf++;
            if (nf == 0) nf = 1;
            int flen = 0;
            for (int j = 0; j < nf; j++) flen += abs((int16_t)rd16(l + 4 * j + 2)) + 1;
            const int16_t *p = benchfall_pc_list(s, d);
            int n = len(p), plen = 0, st = 0;
            for (int k = 0; k < n; k++) plen += abs(p[2 * k + 1]) + 1;
            put(t, d * 2, at);
            for (int k = 0; k < n; k++) {
                int m = st + (abs(p[2 * k + 1]) + 1) / 2, ct = m * flen / plen, j = 0, e = 0;
                while (j < nf - 1 && e + abs((int16_t)rd16(l + 4 * j + 2)) + 1 <= ct) e += abs((int16_t)rd16(l + 4 * j + 2)) + 1, j++;
                if (k == n - 1) j = nf - 1;               /* (over the boards, held: the flip's last) */
                put(t, at, rd16(l + 4 * j)); put(t, at + 2, p[2 * k + 1]);
                at += 4;
                st += abs(p[2 * k + 1]) + 1;
            }
        }
    }
}

int benchfall_pc(const struct SortObj *o)
{
    return RULE(RULE_BENCHFALL) && (o->SPA == SPAbenchcheckr || o->SPA == SPAbenchcheckl) && (o->pflags3 & PF3PC);
}

/* updateanim's step for a bench fall (logic.c: 1 when it played it) */
int benchfall_anim(struct SortObj *o)
{
    int r = RULE(RULE_BENCHFALL);
    if (!r || (o->SPA != SPAbenchcheckr && o->SPA != SPAbenchcheckl)) return 0;
    if (o->SPAnum == 0 && (int16_t)o->SPAcnt < 0) {       /* (the fall starts: whose) */
        if (r == 1 || (r == 2 && randomd0(2))) o->pflags3 |= PF3PC;
        else o->pflags3 &= (uint8_t)~PF3PC;
    }
    if (!(o->pflags3 & PF3PC)) return 0;
    init();
    const uint8_t *a0 = tab[o->SPA == SPAbenchcheckl];
    int16_t d0 = o->facedir;
    if ((g.sflags & HI(sfhor)) && o->SCnum < 0xC) d0 = (int16_t)((d0 - 2) & 7);
    if (o->attribute & HI(3)) d0 = (int16_t)((-d0 + 8) & 7);
    a0 += (int16_t)rd16(a0 + d0 * 2);
    d0 = (int16_t)o->SPAnum;
    uint16_t d2 = rd16(a0 + d0);
    int newtime = (int16_t)o->SPAcnt < 0;
    if (!newtime) {
        o->SPAcnt = (uint16_t)(o->SPAcnt - elapsed);
        if ((int16_t)o->SPAcnt < 0) {
            o->SPAnum += 4;
            d0 = (int16_t)(d0 + 4);
            if ((int16_t)rd16(a0 + d0 - 2) < 0) {         /* (the PC's updateanim at the list's end) */
                o->SPAnum = 0;
                o->pflags &= (uint8_t)~(1 << pfalock);
                o->pflags2 &= (uint8_t)~(1 << pf2aip);
                o->Yvel = 0;
                o->Xvel = 0;
                int right = o->Xpos > 0;                  /* (the cartridge's falls by the box: the PC's mirrored) */
                o->Xpos = (int16_t)pc_x(right ? 0xA0 : -0xA0);
                o->facedir = right ? 6 : 2;
                o->pflags |= 1 << pfalock;
                o->pflags3 &= (uint8_t)~((1 << pf3fall) | PF3PC);
                SetSPA(o, SPAwallright);
                return 1;
            }
            newtime = 1;
        }
    }
    if (newtime) {
        int16_t t = (int16_t)rd16(a0 + d0 + 2);
        if (t < 0) t = (int16_t)-t;
        o->SPAcnt = (uint16_t)t;
    }
    o->glitch = (uint8_t)(o->glitch - (uint8_t)elapsed);
    if (o->glitch & 0x80) {
        o->glitch = 0;
        if (d2 != o->frame) {
            o->frame = d2;
            o->glitch = 4;
        }
    }
    return 1;
}
