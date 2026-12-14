/* The season code's machine (mods/season/season_cpu.h) and the cartridge routines it calls (season_gen.h R_<name>).
 *
 * The season code (mods/season/season_gen.c) is the SEASON=1 ROM's 68000 code, translated line for line. It reads and writes
 * the machine by address: work RAM is the game's struct g (src/mem.h), save RAM and the VDP are the platform's (hal.h),
 * the cartridge is the port's ROM, the season's own data is season_gen.c's, and NHL 95's pictures come from the
 * player's NHL 95 ROM (native/rom95g.c), all at the addresses the generated code uses (SEASON_DELTA above the season
 * ROM's). A call to a cartridge routine runs the port's C of it with the registers the 68000 routine takes and
 * leaves (its asm in NHL94Genesis src/), or, where the season ROM's routine jumps straight into the season
 * (IF SEASON=1 at its start), that season routine. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "rosters.h"
#include "rules.h"
#include "symbols_gen.h"
#include "season_gen.h"
#include "season32_gen.h"
#include "season_equ_gen.h"
#include "season.h"

season_cpu S;

/* ---- the machine's memory ---- */

/* the season's data and NHL 95's pictures by address: rom_ptr's far part (src/rom.h rom_far_hook) */
static const uint8_t *rom95;                              /* (the NHL 95 ROM, or NULL) */
static uint32_t rom95_size;
const uint8_t *(*season_rom95_hook)(uint32_t *size);      /* (the host's: native/rom95g.c rom95g_image) */
/* The league: the season of the cartridge's teams (26, mods/season/season_gen.c) or of a roster set's 32 (the LEAGUE=32 build,
 * mods/season/season32_gen.c, at its own addresses). Hooks name the season's routines by the first's SX_ addresses: with 32
 * teams season_enter takes them to the second's (season32_sx). */
int season_league = 26;
uint32_t season_save_bytes(void) { return SQL(SaveMirrorBytes); }
uint32_t season_linedata(void) { return SQL(SRLineData); }
uint32_t season_mark(void) { return SQL(SRSeasonMark); }   /* (the season mark's save byte: the difficulty mod keeps its season step 2 on) */
/* (a roster set whose format reads (format.ini, divisions.csv: mods/season/leaguefmt.c) plays the LEAGUE=32 season with its own
 * team count, divisions and playoffs; one of 32 teams without them plays it as today's NHL) */
void season_league_power_on(void)
{
    int own = 0;
#ifdef SD32_SeasonFormat
    own = season_format_ok();
#endif
    season_league = RULE(RULE_SEASON) && (rosters.playoff_teams == 32 || own) ? 32 : 26;
    season_teams_power_on();
}
static int in26(uint32_t a) { return a >= SEASON_LO && a < SEASON_HI; }
static int in32(uint32_t a) { return a >= SEASON32_LO && a < SEASON32_HI; }
int season_addr(uint32_t a) { a &= 0xFFFFFF; return in26(a) || in32(a); }
static int sx_cmp(const void *x, const void *y)
{
    uint32_t p = ((const struct season_sx *)x)->sx, q = ((const struct season_sx *)y)->sx;
    return p < q ? -1 : p > q;
}
uint32_t season_sx(uint32_t sx)                             /* (a first-translation SX_/SD_ address in the league's translation) */
{
    static struct season_sx *t;
    if (season_league != 32 || !in26(sx & 0xFFFFFF)) return sx;
    if (!t) {
        t = malloc(season32_nsx * sizeof *t);
        if (!t) abort();
        memcpy(t, season32_sx, season32_nsx * sizeof *t);
        qsort(t, season32_nsx, sizeof *t, sx_cmp);
    }
    struct season_sx k = { sx & 0xFFFFFF, 0 };
    const struct season_sx *f = bsearch(&k, t, season32_nsx, sizeof *t, sx_cmp);
    if (f) return f->at;
    if ((sx & 0xFFFFFF) == SD_SeasonSchedule) return SD32_SeasonSchedule;
    fprintf(stderr, "season: %06X has no LEAGUE=32 routine\n", sx);
    abort();
}
const uint8_t *season_far(uint32_t addr)
{
    const uint8_t *t = season_teams_far(addr);          /* (a roster set's teams and schedule: mods/season/season_teams.c) */
    if (t) return t;
    if (in26(addr) || in32(addr)) {
        const struct season_data *dt = in26(addr) ? season_data : season32_data;
        unsigned n = in26(addr) ? season_ndata : season32_ndata;
        for (unsigned k = 0; k < n; k++) {
            const struct season_data *d = &dt[k];
            if (addr >= d->addr && addr < d->addr + d->size) return d->bytes + (addr - d->addr);
        }
        const uint8_t *p = season_pic_bytes(addr);
        if (p) return p;
    }
    return NULL;
}

void season_rom95(const uint8_t *rom, uint32_t size) { rom95 = rom; rom95_size = size; }
const uint8_t *season_rom95_bytes(uint32_t off, uint32_t n)
{
    if (!rom95 && season_rom95_hook) { rom95 = season_rom95_hook(&rom95_size); season_rom95_hook = NULL; }
    return rom95 && off + n <= rom95_size ? rom95 + off : NULL;
}

static int is_vdp(uint32_t a) { return a >= 0xC00000 && a < 0xC00020; }
static int is_sram(uint32_t a) { return a >= 0x200000 && a < 0x400000; }
static int is_io(uint32_t a) { return a >= 0xA10000 && a < 0xA12000; }

static __attribute__((noreturn)) void bad(const char *what, uint32_t a)
{
    fprintf(stderr, "season: %s at %06X\n", what, a);
    abort();
}

uint8_t s_r8(uint32_t a)
{
    a &= 0xFFFFFF;
    if (a >= 0xE00000) return r8(ram_at(a), 0);
    if (is_sram(a)) return sram_read8(a - 0x200000);
    if (is_io(a)) {
        if (a == 0xA10003 || a == 0xA10005) return pad_read(a);
        return 0;
    }
    if (is_vdp(a)) {
        if (a >= 0xC00008) return vdp_hv8();
        bad("byte read of the VDP", a);
    }
    const uint8_t *t = season_teams_far(a);              /* (a roster set's teams: mods/season/season_teams.c) */
    if (t) return *t;
    return rom_ptr(a)[0];
}
uint16_t s_r16(uint32_t a)
{
    a &= 0xFFFFFF;
    if (is_vdp(a)) {
        if (a < 0xC00004) return vdp_read();
        if (a < 0xC00008) return vdp_status();
        return vdp_hv16();
    }
    return (uint16_t)(s_r8(a) << 8 | s_r8(a + 1));
}
uint32_t s_r32(uint32_t a) { return (uint32_t)s_r16(a) << 16 | s_r16(a + 2); }

void s_w8(uint32_t a, uint32_t v)
{
    a &= 0xFFFFFF;
    if (a >= 0xE00000) { w8(ram_at(a), 0, (uint8_t)v); return; }
    if (is_sram(a)) { if (a & 1) sram_write16((a - 0x200000) & ~1u, (uint16_t)(v & 0xFF)); return; }
    if (is_io(a)) {
        if (a == 0xA10003 || a == 0xA10005 || a == 0xA10009 || a == 0xA1000B) { pad_write(a, (uint8_t)v); return; }
        return;
    }
    bad("byte write", a);
}
void s_w16(uint32_t a, uint32_t v)
{
    a &= 0xFFFFFF;
    if (a >= 0xE00000) { w16(ram_at(a), 0, (uint16_t)v); return; }
    if (is_sram(a)) { sram_write16(a - 0x200000, (uint16_t)v); return; }
    if (is_vdp(a)) {
        if (a < 0xC00004) vdp_data((uint16_t)v);
        else if (a < 0xC00008) vdp_ctrl16((uint16_t)v);
        else bad("write of the HV counter", a);
        return;
    }
    if (a == 0xA11100) { z80_busreq((uint16_t)v); return; }
    if (is_io(a)) return;
    bad("word write", a);
}
void s_w32(uint32_t a, uint32_t v)
{
    a &= 0xFFFFFF;
    if (is_vdp(a)) {
        if (a < 0xC00004) vdp_data32(v);
        else vdp_ctrl(v);
        return;
    }
    if (is_sram(a)) { sram_write16(a - 0x200000, (uint16_t)(v >> 16)); sram_write16(a - 0x200000 + 2, (uint16_t)v); return; }
    s_w16(a, v >> 16);
    s_w16(a + 2, v);
}

/* ---- control ---- */

void season_set_sr(uint32_t v)
{
    S.x = (v >> 4) & 1; S.n = (v >> 3) & 1; S.z = (v >> 2) & 1; S.v = (v >> 1) & 1; S.c = v & 1;
    cpu_set_sr((uint16_t)(v & 0xFF00));
}
uint16_t season_get_sr(void)
{
    return (uint16_t)((cpu_get_sr() & 0xFF00) | S.x << 4 | S.n << 3 | S.z << 2 | S.v << 1 | S.c);
}
void season_ccr_op(char op, uint32_t v, int sr)
{
    uint16_t cur = season_get_sr();
    uint16_t n = op == '|' ? (uint16_t)(cur | v) : op == '&' ? (uint16_t)(cur & (sr ? v : (v | 0xFF00))) : (uint16_t)(cur ^ v);
    if (sr) season_set_sr(n);
    else { S.x = (n >> 4) & 1; S.n = (n >> 3) & 1; S.z = (n >> 2) & 1; S.v = (n >> 1) & 1; S.c = n & 1; }
}
void s_divu(int n, uint32_t s, uint32_t pc)
{
    s &= 0xFFFF;
    if (!s) bad("divide by zero", pc);
    uint32_t q = S.d[n] / s, r = S.d[n] % s;
    if (q > 0xFFFF) { S.v = 1; S.c = 0; S.n = 1; return; }
    S.d[n] = r << 16 | q;
    S.n = (q & 0x8000) != 0; S.z = q == 0; S.v = 0; S.c = 0;
}
void s_divs(int n, uint32_t s, uint32_t pc)
{
    int32_t dv = (int16_t)(s & 0xFFFF);
    if (!dv) bad("divide by zero", pc);
    int32_t dd = (int32_t)S.d[n];
    int64_t q = (int64_t)dd / dv, r = (int64_t)dd % dv;
    if (q > 32767 || q < -32768) { S.v = 1; S.c = 0; S.n = 1; return; }
    S.d[n] = (uint32_t)(r & 0xFFFF) << 16 | (uint32_t)(q & 0xFFFF);
    S.n = (q & 0x8000) != 0; S.z = q == 0; S.v = 0; S.c = 0;
}

static const struct season_entry *entry_at(uint32_t addr)
{
    const struct season_entry *E = in32(addr) ? season32_entries : season_entries;
    unsigned n = in32(addr) ? season32_nentries : season_nentries;
    unsigned lo = 0, hi = n;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (E[mid].addr < addr) lo = mid + 1;
        else hi = mid;
    }
    return lo < n && E[lo].addr == addr ? &E[lo] : NULL;
}

/* a cartridge routine the season code calls by an address it keeps (jsr (a0)) */
static void (*retail_by_addr(uint32_t addr))(void)
{
    static const struct { uint32_t addr; void (*fn)(void); } t[] = {
        { SYM_printsmall, R_printsmall }, { SYM_print, R_print }, { SYM_printbig, R_printbig },
        { SYM_rtss2, NULL },
    };
    for (size_t k = 0; k < sizeof t / sizeof *t; k++) if (t[k].addr == addr) return t[k].fn;
    bad("computed call of a cartridge routine not wired", addr);
}

int (*season_call_hook)(uint32_t *addr);                 /* (native/ext.h ext_season_call: native/main.c sets it) */
void season_call(uint32_t addr, uint32_t ret)
{
    addr &= 0xFFFFFF;
    if (season_call_hook && season_addr(addr) && season_call_hook(&addr)) return;
    addr &= 0xFFFFFF;
    if (season_addr(addr)) {
        const struct season_entry *e = entry_at(addr);
        if (!e) bad("computed call into the middle of a season routine", addr);
        uint32_t sp0 = S.a[7];
        S.a[7] -= 4; s_w32(S.a[7], ret);
        e->fn(e->entry);
        if (S.a[7] != sp0) season_stack_fault(addr);
        return;
    }
    void (*fn)(void) = retail_by_addr(addr);
    if (fn) fn();
}
void season_jump(uint32_t addr)
{
    addr &= 0xFFFFFF;
    if (season_addr(addr)) {
        const struct season_entry *e = entry_at(addr);
        if (!e) bad("computed jump into the middle of a season routine", addr);
        e->fn(e->entry);
        return;
    }
    void (*fn)(void) = retail_by_addr(addr);
    if (fn) fn();
    S.a[7] += 4;                                          /* (the cartridge routine's rts: the jumper's return) */
}
void season_stack_fault(uint32_t pc) { bad("the stack is not where a call left it", pc); }
void season_bad_entry(int group, int entry) { fprintf(stderr, "season: group %d has no entry %d\n", group, entry); abort(); }
void season_fell_off(uint32_t pc) { bad("ran past the end of a routine", pc); }

/* a busy loop of the season code polling a vblank's work (Vcount, a fade): the next vblank, as the 68000 would
 * have waited for the interrupt */
void season_poll_wait(void) { hal_wait_vblank(); }

/* entering the season code from the port's C (a hook, the vblank): its registers kept for whatever season code is
 * running underneath, the stack below it */
static int depth;
int season_running(void) { return depth > 0; }                  /* (season code is on: its screens, not the setup menu, are up; read from the window's thread too) */
void season_reset(void) { depth = 0; S.a[7] = 0xFFFFFF00u; }
void season_jsr(uint32_t addr)                            /* (a jsr from season code's context: S as it is) */
{
    const struct season_entry *e = entry_at(addr & 0xFFFFFF);
    if (!e) bad("no season routine", addr);
    uint32_t sp0 = S.a[7];
    S.a[7] -= 4; s_w32(S.a[7], 0);
    e->fn(e->entry);
    if (S.a[7] != sp0) season_stack_fault(addr);
}
void season_enter(uint32_t addr, const season_cpu *in, season_cpu *out)
{
    season_cpu saved = S;
    if (in) { memcpy(S.d, in->d, sizeof S.d); memcpy(S.a, in->a, 7 * sizeof S.a[0]); }
    if (depth == 0) S.a[7] = 0xFFFFFF00u;
    depth++;
    season_jsr(season_sx(addr));
    depth--;
    if (out) *out = S;
    S = saved;
}
/* the vblank handler at a season address (CupVBlank): an interrupt, so all of S kept, the stack as for an rte */
int season_vblank(uint32_t addr)
{
    addr &= 0xFFFFFF;
    if (!season_addr(addr)) return 0;
    const struct season_entry *e = entry_at(addr);
    if (!e) bad("no season vblank handler", addr);
    season_cpu saved = S;
    if (depth == 0) S.a[7] = 0xFFFFFF00u;
    depth++;
    uint32_t sp0 = S.a[7];
    S.a[7] -= 6; s_w16(S.a[7], cpu_get_sr()); s_w32(S.a[7] + 2, 0);
    e->fn(e->entry);
    if (S.a[7] != sp0) season_stack_fault(addr);
    depth--;
    S = saved;
    return 1;
}

/* rom_ptr past the cartridge and the roster sets' art, and call68k of a season address: the season's */
extern const uint8_t *rom95g_image(uint32_t *size) __attribute__((weak));   /* (native/rom95g.c, where the host has it) */
__attribute__((constructor)) static void install(void)
{
    if (rom95g_image) season_rom95_hook = rom95g_image;
    rom_far_hook = season_far;
    call68k_far_hook = season_vblank;
}

/* ---- the cartridge's routines ---- */

#define W(n) ((uint16_t)S.d[n])
#define SETW(n, v) (S.d[n] = (S.d[n] & 0xFFFF0000u) | (uint16_t)(v))
static uint32_t past_string(uint32_t s) { return s + m16(s); }

/* the inline String after the call: printz and its kin take it as host bytes, its length first */
static const uint8_t *inline_bytes(uint32_t a, unsigned *n) { *n = m16(a); return rom_ptr(a & 0xFFFFFF); }
void R_printz(uint32_t data) { unsigned n; const uint8_t *s = inline_bytes(data, &n); printz(s, n); }
void R_printsmallz(uint32_t data) { unsigned n; const uint8_t *s = inline_bytes(data, &n); printsmallz(s, n); }
void R_printbigz(uint32_t data) { unsigned n; const uint8_t *s = inline_bytes(data, &n); printbigz(s, n); }
void R_appendz(uint32_t data) { unsigned n; const uint8_t *s = inline_bytes(data, &n); appendz(s, n, S.a[3]); S.a[1] = past_string(data); }
void R_print(void) { S.a[1] = print(S.a[1]); }
void R_printsmall(void) { S.a[1] = printsmall(S.a[1]); }
void R_printbig(void) { uint32_t s = S.a[1]; printbig(s); S.a[1] = past_string(s); }
void R_appstring(void) { uint32_t s = S.a[1]; appstring(s, S.a[3]); S.a[1] = past_string(s); }
void R_PushNumberWidth(void) { S.a[1] = PushNumberWidth(W(0), W(1)); }
void R_DecompressGraphicsWithRemap(uint32_t data) { SETW(4, DecompressGraphicsWithRemap(S.a[2], W(4), data)); }
void R_DecompressGraphicsPlain(void) { SETW(4, DecompressGraphicsPlain(S.a[2], W(4))); }
void R_dobitmap(void) { SETW(4, dobitmap(S.a[0], S.a[1], S.a[2], W(0), W(1), W(2), W(3), W(4), W(5))); }
void R_eraser(void) { eraser(W(0), W(1), W(2)); }
void R_Framer(void) { Framer(W(0), W(1)); }
void R_NameEntryFramer(void) { NameEntryFramer(W(0), W(1)); }
void R_forceblack(void) { forceblack(); }
void R_setVram(void) { setVram(W(0)); }
void R_SetScroll2(void) { SetScroll2(); }
void R_cramfade(void) { cramfade(); }
void R_MenuWaitVblank(void) { MenuWaitVblank(); }
void R_p_music_vblank(void) { p_music_vblank(); }
void R_stop_current_song(void) { stop_current_song(W(0)); }
void R_song(void) { song((int16_t)s_r16(S.a[7])); }       /* (the number word the caller pushed: above the return address the jsr left) */
void R_setupIceRinkPal(void) { setupIceRinkPal(); }
void R_DoDMA(void) { DoDMA(S.a[0], W(0), W(1)); }
void R_DoFill(void) { DoFill(W(0), W(1), W(2)); }
void R_Vmaddr(void)                                       /* (middle94.asm: d0 the command, a0 = Vdata) */
{
    Vmaddr(W(0));
    uint32_t d0 = S.d[0] << 2;
    d0 = (d0 & 0xFFFF0000u) | ((uint16_t)d0 >> 2);
    d0 = (d0 & 0xFFFF0000u) | (uint16_t)(d0 | 0x4000);
    d0 = d0 << 16 | d0 >> 16;
    d0 = (d0 & 0xFFFF0000u) | (d0 & 3);
    S.d[0] = d0;
    S.a[0] = 0xC00000;
}
/* the stock save routines: the ROM's savemap mod renames them NAME_0 and wraps NAME in its save RAM window
   (SramIn / SramOut, a no-op here: the season image's ROM end is below 2 MB) */
void R_ReadSRAM_0(void) { ReadSRAM(S.d[0], S.d[1], S.a[0]); }
void R_WriteSRAM_0(void) { WriteSRAM(S.d[0], S.d[1], S.a[0]); }
void R_MakeSRAMChecksum_0(void) { MakeSRAMChecksum(); }
void R_ClearSRAM_0(void) { ClearSRAM(); }
void R_InitSaveRAM_0(void) { InitSaveRAM(); }
static void joy(void (*rd)(uint16_t *, uint16_t *, uint16_t *, uint16_t *))
{
    uint16_t d0, d1, d2, d3;
    rd(&d0, &d1, &d2, &d3);
    SETW(0, d0); SETW(1, d1); SETW(2, d2); SETW(3, d3);
}
void R_ReadJoy1(void) { joy(ReadJoy1); }
void R_ReadJoy2(void) { joy(ReadJoy2); }
void R_ReadJoy3(void) { joy(ReadJoy3); }
void R_ReadJoy4(void) { joy(ReadJoy4); }
void R_orjoy(void)                                        /* (d1 the presses of all; d0, d2, d3 the last pad's) */
{
    static uint16_t last_vcount;
    static int have;
    uint16_t acc, vc = s_r16(0xFFFFB03Eu);                /* (vcount: a read in the same frame as the last one is a loop that spins on
                                                           * the pads, as Play Until's window does (MenuPlayUntil .input): on the
                                                           * cartridge the vblank comes under it; here it must be waited for, or the
                                                           * pads never change) */
    if (have && vc == last_vcount) { season_poll_wait(); vc = s_r16(0xFFFFB03Eu); }
    last_vcount = vc; have = 1;
    R_ReadJoy1(); acc = W(1);
    R_ReadJoy2(); acc |= W(1);
    if (g.FourWayPlay) { R_ReadJoy3(); acc |= W(1); R_ReadJoy4(); acc |= W(1); }
    SETW(1, acc);
    f_logic(2, acc);
}
void R_nodiag(void) { uint16_t d1 = W(1); nodiag(&d1, W(3)); SETW(1, d1); }
uint16_t season_press_once;                               /* (mods/season/season.h) */
void R_ProcessInputWithRepeat(void)
{
    uint16_t d1 = W(1);
    ProcessInputWithRepeat(&d1, W(2), W(3));
    d1 |= season_press_once; season_press_once = 0;
    SETW(1, d1);
}
void R_randomd0(void)                                     /* (middle94.asm, to the bit: d0's high word and the flags too) */
{
    uint16_t range = W(0);
    uint32_t seed = g.seed;
    uint32_t d0 = (seed & 0xFFFF) * 0xE62Du, d1 = (seed & 0xFFFF) * 0xBB40u, d2 = (seed >> 16) * 0xE62Du;
    d1 = (d1 & 0xFFFF0000u) | (uint16_t)(d1 + d2);
    d0 = d0 << 16 | d0 >> 16;
    d0 = (d0 & 0xFFFF0000u) | (uint16_t)(d0 + d1);
    d0 = d0 << 16 | d0 >> 16;
    d0 += 1;
    g.seed = d0;
    d0 = (uint32_t)((int32_t)d0 >> 8);
    d0 = (d0 & 0xFFFF) * range;
    d0 = d0 << 16 | d0 >> 16;
    S.d[0] = d0;
    f_logic(4, d0);
}
void R_randomd0s(void)
{
    uint16_t range = W(0);
    SETW(0, (uint16_t)(range << 1));
    R_randomd0();
    uint32_t r = f_sub(2, range, W(0));
    SETW(0, r);
}
void R_AdvanceStringPtr(void)
{
    uint16_t n = W(0);
    uint32_t a1 = S.a[1];
    while (n-- != 0) a1 += (uint32_t)(int16_t)m16(a1);
    S.a[1] = a1;
    SETW(0, 0xFFFF);
}
void R_AttribAdjust(void) { int16_t v = (int16_t)W(0); if (v < 0x32) v = (int16_t)((v >> 1) + 0x19); SETW(0, v); }
void R_ConvertByteToDigits(void)
{
    uint8_t b = (uint8_t)S.d[0];
    uint8_t hi = (uint8_t)(b >> 4);
    if (hi == 0) hi = 0xF0;
    s_w8(S.a[1]++, (uint8_t)(hi + 0x30));
    s_w8(S.a[1]++, (uint8_t)((b & 0xF) + 0x30));
}
void R_FinalizeTextBuffer(void)
{
    uint32_t base = RAM_BASE + RAM_OFF_mesarea;
    uint16_t n = (uint16_t)(S.a[1] - base);
    if (n & 1) { s_w8(S.a[1]++, 0); n++; }
    S.a[1] = base;
    SETW(0, n);
    s_w16(base, n);
}
void R_GetPlayerNumInitial(void) { S.a[1] = GetPlayerNumInitial(); }
void R_CalcAttrib(void) { uint16_t div; SETW(0, CalcAttrib(W(0), team_at(ram_at(S.a[2])), S.d[4], &div)); SETW(1, div); }
void R_GetGoalieCount(void) { season_jsr(SX_GoalieCountHook); }   /* (stats94.asm: jmp (GoalieCountHook).l with SEASON=1) */
void R_ClearGameStats(void) { ClearGameStats(); }
void R_clearTeamStats(void) { clearTeamStats(); }
void R_ReadNameLog(void) { ReadNameLog(); }
void R_UpdatePlayoffLevel(void) { UpdatePlayoffLevel(); }
void R_PlayoffScreen(void) { PlayoffScreen(); }
void R_MakeTree(void) { MakeTree(); }
void R_ClearShootout(void) { ClearShootout(); }   /* (a season shootout: SeasonShootoutStart) */
void R_ExitStatsScreen(void) { ExitStatsScreen(); }
void R_ExitToOpening(void) { season_reset(); ExitToOpening(); }
void R_Opening2(void) { season_reset(); restart_at(Opening2); }
void R_GameSetUpMenu(void) { GameSetUpMenu(); }
void R_SetSframe(void)                                    /* (video94.asm, on the machine's bytes: a6 the sprite list, d6 the count) */
{
    if ((int16_t)W(6) >= 0x40) return;
    uint32_t a0 = S.a[0] + s_r32(S.a[0] + 4);
    uint16_t idx = (uint16_t)(W(2) * 2);
    int16_t n = (int16_t)(((uint16_t)(s_r16(a0 + idx + 2) - s_r16(a0 + idx)) >> 3) - 1);
    a0 += s_r16(a0 + idx);
    for (; n >= 0; n--, a0 += 8) {
        s_w16(S.a[6], (uint16_t)(s_r16(a0 + 2) + W(1))); S.a[6] += 2;
        s_w8(S.a[6]++, s_r8(a0 + 7));
        s_w8(S.a[6]++, (uint8_t)W(6));
        s_w16(S.a[6], (uint16_t)((s_r16(a0 + 6) & 0xF800) + s_r16(a0 + 4) + W(3))); S.a[6] += 2;
        s_w16(S.a[6], (uint16_t)(s_r16(a0) + W(0))); S.a[6] += 2;
        SETW(6, W(6) + 1);
        if (W(6) == 0x40) break;
    }
}
void R_getFgtbyte(void) { SETW(0, (uint16_t)(s_r8(S.a[2] + 0x74) >> 2)); }   /* (ui94.asm: d0 = fighting(a2) / 4; SeasonFgtbyte's jmp) */
