/* The season code's machine (mods/season/season_gen.c, translated from the SEASON=1 ROM by tools/season_xlat.py): the 68000's
 * registers and condition codes, and its memory by address (mods/season/season_rt.c). Each instruction of the season ROM is a
 * line of C on these, so the season runs as the cartridge would run it: the same RAM, save RAM and VDP writes. */
#pragma once
#include <stdint.h>

typedef struct { uint32_t d[8], a[8]; uint8_t x, n, z, v, c; } season_cpu;
extern season_cpu S;

/* memory: work RAM ($FF0000-$FFFFFF), save RAM ($200000), the VDP ($C00000), the cartridge, the season's data and
 * NHL 95's pictures (past SEASON_DELTA) */
uint8_t s_r8(uint32_t a);
uint16_t s_r16(uint32_t a);
uint32_t s_r32(uint32_t a);
void s_w8(uint32_t a, uint32_t v);
void s_w16(uint32_t a, uint32_t v);
void s_w32(uint32_t a, uint32_t v);

/* control: a computed jsr / jmp (the season's own routines, or the cartridge's by its address), faults */
void season_call(uint32_t addr, uint32_t ret);
void season_jump(uint32_t addr);
__attribute__((noreturn)) void season_stack_fault(uint32_t pc);
__attribute__((noreturn)) void season_bad_entry(int group, int entry);
__attribute__((noreturn)) void season_fell_off(uint32_t pc);
void season_ext_at(uint32_t routine, int at_return);
uint32_t season_subst(int k, uint32_t base, uint32_t off);   /* (art made for a roster set in place of the season's: 0 Teamblocksmap, 1 CalOpponentMap, 2 CalMonthMap: mods/season/season_teams.c) */   /* (an extension's place: native/ext.h ext_season_at) */
void season_poll_wait(void);                      /* (a busy loop on what a vblank changes: wait for it) */
void season_set_sr(uint32_t v);
uint16_t season_get_sr(void);
void season_ccr_op(char op, uint32_t v, int sr);
void s_divu(int n, uint32_t s, uint32_t pc);
void s_divs(int n, uint32_t s, uint32_t pc);

#define S_MASK(sz) ((sz) == 1 ? 0xFFu : (sz) == 2 ? 0xFFFFu : 0xFFFFFFFFu)
#define S_SIGN(sz) ((sz) == 1 ? 0x80u : (sz) == 2 ? 0x8000u : 0x80000000u)

static inline void f_logic(int sz, uint32_t r)
{
    r &= S_MASK(sz);
    S.n = (r & S_SIGN(sz)) != 0; S.z = r == 0; S.v = 0; S.c = 0;
}
static inline uint32_t f_add(int sz, uint32_t s, uint32_t d)
{
    uint32_t m = S_MASK(sz), r = (d + s) & m;
    s &= m; d &= m;
    S.c = S.x = (uint64_t)s + d > m;
    S.v = ((~(s ^ d)) & (r ^ d) & S_SIGN(sz)) != 0;
    S.n = (r & S_SIGN(sz)) != 0; S.z = r == 0;
    return r;
}
static inline uint32_t f_sub(int sz, uint32_t s, uint32_t d)          /* d - s */
{
    uint32_t m = S_MASK(sz), r = (d - s) & m;
    s &= m; d &= m;
    S.c = S.x = s > d;
    S.v = ((s ^ d) & (r ^ d) & S_SIGN(sz)) != 0;
    S.n = (r & S_SIGN(sz)) != 0; S.z = r == 0;
    return r;
}
static inline void f_cmp(int sz, uint32_t s, uint32_t d)
{
    uint8_t x = S.x;
    f_sub(sz, s, d);
    S.x = x;
}

/* shifts: count 0 leaves X, clears C */
static inline uint32_t s_lsl(int sz, uint32_t cnt, uint32_t v)
{
    uint32_t m = S_MASK(sz);
    v &= m;
    if (cnt == 0) { S.c = 0; }
    else {
        uint64_t w = (uint64_t)v << cnt;
        S.c = S.x = cnt <= (uint32_t)sz * 8 ? (uint8_t)((w >> (sz * 8)) & 1) : 0;
        v = (uint32_t)w & m;
    }
    S.n = (v & S_SIGN(sz)) != 0; S.z = v == 0; S.v = 0;
    return v;
}
static inline uint32_t s_lsr(int sz, uint32_t cnt, uint32_t v)
{
    uint32_t m = S_MASK(sz);
    v &= m;
    if (cnt == 0) { S.c = 0; }
    else {
        S.c = S.x = cnt <= (uint32_t)sz * 8 ? (uint8_t)((v >> (cnt - 1)) & 1) : 0;
        v = cnt >= 32 ? 0 : (v >> cnt);
    }
    S.n = (v & S_SIGN(sz)) != 0; S.z = v == 0; S.v = 0;
    return v;
}
static inline uint32_t s_asl(int sz, uint32_t cnt, uint32_t v)
{
    uint32_t m = S_MASK(sz), sg = S_SIGN(sz);
    v &= m;
    uint8_t vf = 0;
    if (cnt == 0) { S.c = 0; }
    else {
        for (uint32_t k = 0; k < cnt; k++) {
            uint32_t was = v & sg;
            S.c = S.x = was != 0;
            v = (v << 1) & m;
            if ((v & sg) != was) vf = 1;
        }
    }
    S.n = (v & sg) != 0; S.z = v == 0; S.v = vf;
    return v;
}
static inline uint32_t s_asr(int sz, uint32_t cnt, uint32_t v)
{
    uint32_t m = S_MASK(sz), sg = S_SIGN(sz);
    v &= m;
    if (cnt == 0) { S.c = 0; }
    else {
        for (uint32_t k = 0; k < cnt; k++) {
            S.c = S.x = v & 1;
            v = (v >> 1) | (v & sg);
        }
    }
    S.n = (v & sg) != 0; S.z = v == 0; S.v = 0;
    return v;
}
static inline uint32_t s_rol(int sz, uint32_t cnt, uint32_t v)
{
    uint32_t m = S_MASK(sz), bits = (uint32_t)sz * 8;
    v &= m;
    S.c = 0;
    for (uint32_t k = 0; k < cnt; k++) { S.c = (v >> (bits - 1)) & 1; v = ((v << 1) | S.c) & m; }
    S.n = (v & S_SIGN(sz)) != 0; S.z = v == 0; S.v = 0;
    return v;
}
static inline uint32_t s_ror(int sz, uint32_t cnt, uint32_t v)
{
    uint32_t m = S_MASK(sz), bits = (uint32_t)sz * 8;
    v &= m;
    S.c = 0;
    for (uint32_t k = 0; k < cnt; k++) { S.c = v & 1; v = (v >> 1) | ((uint32_t)S.c << (bits - 1)); }
    S.n = (v & S_SIGN(sz)) != 0; S.z = v == 0; S.v = 0;
    return v;
}
