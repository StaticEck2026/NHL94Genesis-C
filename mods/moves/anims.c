/* The animations of mods/moves/moves.c, in the 94 cartridge's SPAlist format (8 direction offsets from the table, an attribute word, then
 * frame / time pairs ending in a negative time; updateanim reads them through spa_table): NHL 95 Genesis's fake shots and drop passes
 * (the cartridge's own swing frames: NHL 95 has the same ones), and the shot blocks (RULE_SHOTBLOCK). Their numbers are mods/moves/anims.h's;
 * the other numbers from MOD_SPA are an extension's (src/rules.h anims_ext; mods/cartridge.c none).
 *
 * The blocks are pictures the 94 cartridge does not have: NHL 95 PC's (frames.asm SPAblockleft .. SPAblockknee), drawn from the PC
 * game's files when the host has them (mod_frame_pc). Each such picture gets a frame number of its own from MODF_BASE (then from
 * MODF_BASE2), a mod frame, and stands for a cartridge frame of the same kind (mod_frame): the slides for falling forward, the blocks
 * for the duck. That frame's art is what a host without the PC's files shows, and its hot spot is where the stick is (GetHot). The
 * numbers are given in one fixed order, these first, then an extension's (anims_mf), so every machine has the same. */
#include "game.h"
#include "rom.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "anims.h"
#include <string.h>

static uint8_t tab[MA_COUNT][MA_STRIDE];
static uint8_t *cur;
static int cur_at;

static void put(uint8_t *t, int at, int v) { t[at] = (uint8_t)((uint16_t)v >> 8); t[at + 1] = (uint8_t)v; }
static void begin(int n) { cur = tab[n]; memset(cur, 0, MA_STRIDE); cur_at = 0x12; put(cur, 0x10, 0); }
static void dir(int d) { put(cur, d * 2, cur_at); }
static void add(int fr, int t) { if (cur_at + 4 <= MA_STRIDE) { put(cur, cur_at, fr); put(cur, cur_at + 2, t); cur_at += 4; } }

/* ---- the mod frames ---- */
#define MODF_N1 (0x400 - MODF_BASE)                       /* (a replay keeps a frame in 10 bits) */
#define MODF_MAX (MODF_N1 + MODF_BASE - MODF_BASE2)
static uint16_t mf_pc[MODF_MAX], mf_cart[MODF_MAX];
static int mf_n;

/* mod frame i's number: MODF_BASE up, then MODF_BASE2 up; and back (-1: not one) */
static int mf_num(int i) { return i < MODF_N1 ? MODF_BASE + i : MODF_BASE2 + i - MODF_N1; }
static int mf_index(unsigned fr) { return fr >= MODF_BASE && fr < 0x400 ? (int)fr - MODF_BASE : fr >= MODF_BASE2 && fr < MODF_BASE ? (int)fr - MODF_BASE2 + MODF_N1 : -1; }

/* the mod frame of PC picture pc, standing for cartridge frame cart (the first one given for a picture keeps it) */
static int mf(int pc, int cart)
{
    for (int i = 0; i < mf_n; i++) if (mf_pc[i] == pc) return mf_num(i);
    if (mf_n >= MODF_MAX) return cart;                    /* (never: the port's and an extension's together are far fewer) */
    mf_pc[mf_n] = (uint16_t)pc;
    mf_cart[mf_n] = (uint16_t)cart;
    return mf_num(mf_n++);
}

/* the PC's block pictures, by direction: in front (f0, f1) and on a knee (k0, k1) (frames.asm SPAblockfront, SPAblockknee) */
static const int16_t f0[8] = { 1104, 1107, 1110, 1113, 1116, 1119, 1122, 1125 }, f1[8] = { 1105, 1108, 1111, 1114, 1117, 1120, 1122, 1126 };
static const int16_t k0[8] = { 1105, 1108, 1111, 1114, 1117, 1120, 1122, 1125 }, k1[8] = { 1106, 1109, 1112, 1115, 1118, 1121, 1124, 1127 };
/* 95G's SPAblock gets up through its fall forward frame 4 of these directions, then frame 5 of its own (frames95.asm) */
static const int8_t up_dir[8] = { 7, 0, 1, 2, 3, 6, 7, 0 };

static void anims_init(void)
{
    static int done;
    if (done) return;
    done = 1;
    const int sw = SPFswing;
    /* NHL 95 Genesis's: the whole swing, faster, ending without the puck leaving (frames95.asm SPAfakeshotf / b) */
    static const int8_t gf[9] = { 2, 1, 0, 0, 1, 2, 3, 4, 5 }, gb[9] = { 3, 4, 5, 5, 5, 4, 3, 2, 1 };
    begin(MA_FAKEF_G);
    for (int d = 0; d < 8; d++) { dir(d); for (int k = 0; k < 9; k++) add(sw + 6 * d + gf[k], k < 8 ? 3 : -8); }
    begin(MA_FAKEB_G);
    for (int d = 0; d < 8; d++) { dir(d); for (int k = 0; k < 9; k++) add(sw + 6 * d + gb[k], k < 8 ? 3 : -8); }
    /* 95G's drop passes (SPAdroppass; SPApassb2 is 95's own backhand swing, the 94 cartridge's backhand is its forehand frames
     * back to front, as SPApassb) */
    begin(MA_DROP_G);
    for (int d = 0; d < 8; d++) { dir(d); add(sw + 6 * d + 2, 4); add(sw + 6 * d + 3, -20); }
    begin(MA_DROPB_G);
    for (int d = 0; d < 8; d++) { dir(d); add(sw + 6 * d + 3, 4); add(sw + 6 * d + 2, 4); add(sw + 6 * d + 2, -10); }
    /* the PC's slides: down on the ice, up again, a crouch, skating (frames.asm SPAblockleft / right) */
    begin(MA_BLOCKL);
    for (int d = 0; d < 8; d++) {
        int s = SPFfallfwd + 4 * d + 1;
        dir(d); add(mf(1072 + 2 * d, s), 8); add(mf(1073 + 2 * d, s + 1), 24);
        add(SPFfallfwd + 4 * ((d + 2) & 7) + 3, 8); add(SPFduck + ((d + 2) & 7), 8); add(SPFskate + 5 * ((d + 1) & 7), -4);
    }
    begin(MA_BLOCKR);
    for (int d = 0; d < 8; d++) {
        int s = SPFfallfwd + 4 * d + 1;
        dir(d); add(mf(1088 + 2 * d, s), 8); add(mf(1089 + 2 * d, s + 1), 24);
        add(SPFfallfwd + 4 * ((d + 6) & 7) + 3, 8); add(SPFduck + ((d + 6) & 7), 8); add(SPFskate + 5 * ((d + 7) & 7), -4);
    }
    begin(MA_BLOCKF);
    for (int d = 0; d < 8; d++) { dir(d); add(mf(f0[d], SPFduck + d), 8); add(mf(f1[d], SPFduck + d), 20); add(mf(f0[d], SPFduck + d), -8); }
    begin(MA_BLOCKK);
    for (int d = 0; d < 8; d++) { dir(d); add(mf(k0[d], SPFduck + d), 8); add(mf(k1[d], SPFduck + d), 24); add(mf(k0[d], SPFduck + d), -8); }
    /* 95G's block (SPAblock: down, held 40, then up through the fall forward), in the PC's block pictures */
    begin(MA_BLOCK_G);
    for (int d = 0; d < 8; d++) {
        dir(d); add(mf(f0[d], SPFduck + d), 4); add(mf(f1[d], SPFduck + d), 4); add(mf(k1[d], SPFduck + d), 40);
        add(SPFfallfwd + 4 * up_dir[d] + 3, 8); add(SPFduck + d, -8);
    }
    if (anims_ext) anims_ext->table(-1);                  /* (an extension's frames now, after these: each frame has its number before
                                                           *  any is asked for, whichever is asked first, a state's or a replay's) */
}

int anims_mf(int pc, int cart)
{
    anims_init();
    return mf(pc, cart);
}

int anims_mf_of(int pc)
{
    anims_init();
    for (int i = 0; i < mf_n; i++) if (mf_pc[i] == pc) return mf_num(i);
    return -1;
}

const uint8_t *mod_spa_table(uint16_t spa)
{
    anims_init();
    int n = ma_of(spa);
    if (n >= 0 && ma_port(n)) return tab[n];
    const uint8_t *t = anims_ext ? anims_ext->table(n) : NULL;   /* (an extension's) */
    return t ? t : tab[MA_FAKEF_G];
}

uint16_t mod_frame(uint16_t fr)
{
    int i = mf_index(fr);
    if (i < 0) return fr;
    anims_init();
    return i < mf_n ? mf_cart[i] : SPFskatewp;
}

int mod_frame_pc(uint16_t fr)
{
    int i = mf_index(fr);
    if (i < 0) return -1;
    anims_init();
    return i < mf_n ? mf_pc[i] : -1;
}
