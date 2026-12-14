/* sram94.asm: the battery save RAM, one byte in the odd half of each word at $200000. */
#include "game.h"
#include <string.h>
#include "hal.h"
#include "symbols_gen.h"
#include "rules.h"
#define MIRROR_BYTES() (SAVE_BYTES() > SEASON_MIRROR ? SEASON_MIRROR : SAVE_BYTES())   /* (work RAM's copy of save RAM) */

/* sram94.asm:InitSaveRAM. Copy save RAM to work RAM $0000-$1FFF and check it (ValidateSRAM); a
 * bad one is cleared and read again. With the vblank counting Vcount only (VBcount). Two
 * power-on tests that never return: Start+A+C held writes and reads back every bit of every
 * byte, then $12 $34 $56 $78 to bytes 0-3, and flashes the screen green (red at the first bad
 * byte); Start+B+C held flashes green if bytes 0-3 are $12345678, else red. */
void InitSaveRAM(void)
{
    g.VBint = SYM_VBcount;
    cpu_set_sr(0x2500);
    g.ValidSRAM = 0;
    uint16_t d0, d1, d2, held;
    ReadJoy1(&d0, &d1, &d2, &held);
    uint16_t colour = 0xE, step = 2;                      /* red, fading by 2 a frame */
    if ((uint8_t)held == 0xE0) {
        for (uint32_t off = 0; off < 0x4000; off += 2)
            for (uint16_t bit = 1; bit < 0x100; bit <<= 1) {
                sram_write16(off, bit);
                if (sram_read8(off + 1) != (uint8_t)bit) goto flash;
            }
        sram_write16(0, 0x12); sram_write16(2, 0x34);     /* (two move.l: a word to each byte) */
        sram_write16(4, 0x56); sram_write16(6, 0x78);
        colour = 0xE0; step = 0x20;                       /* green */
        goto flash;
    }
    if ((uint8_t)held == 0xB0) {
        uint32_t v = 0;
        for (uint32_t off = 1; off < 8; off += 2) v = v << 8 | sram_read8(off);
        if (v == 0x12345678) { colour = 0xE0; step = 0x20; }
        goto flash;
    }
    ReadSRAM(0, MIRROR_BYTES(), RAM_BASE);
    ValidateSRAM();
    if ((int16_t)g.ValidSRAM >= 0) return;
    if (RULE(RULE_SEASON)) {                              /* (season: a cartridge's save keeps its records, KeepRetailSave) */
        KeepRetailSave();
        if ((int16_t)g.ValidSRAM >= 0) return;
    }
    ClearSRAM();
    ReadSRAM(0, MIRROR_BYTES(), RAM_BASE);
    ValidateSRAM();
    return;
flash:
    for (uint16_t c = colour;; c = (uint16_t)(c - step)) {
        vdp_ctrl(CRAM_W);                                 /* colour 0: the background */
        vdp_data(c & colour);
        SRAMWaitVblank();
    }
}

/* sram94.asm:SRAMWaitVblank. Wait for the next vblank. */
void SRAMWaitVblank(void)
{
    MenuWaitVblank();
}

/* sram94.asm:VBcount. The vblank while InitSaveRAM runs: Vcount + 1 only. */
void VBcount(void)
{
    g.Vcount++;
}

/* sram94.asm:ValidateSRAM. Check the copy of save RAM at work RAM 0: byte $1FFF must be the sum
 * of bytes 0-$1FFD and byte $1FFE its complement. ValidSRAM = 0 if so, else $FF in its high
 * byte. */
static int sum_bad(uint32_t n)                         /* (the check of the n byte copy at work RAM 0: its last two bytes) */
{
    rp ram = ram_at(RAM_BASE);
    uint8_t sum = 0;
    for (uint32_t i = 0; i < n - 2; i++) sum = (uint8_t)(sum + r8(ram, (int32_t)i));
    return (r8(ram, (int32_t)n - 1) != sum) + (r8(ram, (int32_t)n - 2) != (uint8_t)~sum) + ((uint8_t)~r8(ram, (int32_t)n - 2) != r8(ram, (int32_t)n - 1));
}
static int sram_sum_bad(uint32_t n)                    /* (the same, summed in save RAM itself: a 64 KB season save, past work RAM's copy) */
{
    uint8_t sum = 0;
    for (uint32_t o = 0; o < n - 2; o++) sum = (uint8_t)(sum + sram_read8(o * 2 + 1));
    uint8_t a = sram_read8((n - 1) * 2 + 1), b = sram_read8((n - 2) * 2 + 1);
    return (a != sum) + (b != (uint8_t)~sum) + ((uint8_t)~b != a);
}
void ValidateSRAM(void)
{
    int bad = SAVE_BYTES() > SEASON_MIRROR ? sram_sum_bad(SAVE_BYTES()) : sum_bad(SAVE_BYTES());                      /* (season: SaveMirrorBytes $8000, the sum at $7FFF) */
    if (!bad) g.ValidSRAM = 0;
    else ST_W(g.ValidSRAM);
}

/* sram94.asm:ClearSRAM. Zero work RAM $0000-$1FFF but byte $1FFE = $FF (the checksum of
 * zeros), write it to save RAM, then byte 0 = 1 to save RAM byte 1, then MakeSRAMChecksum. */
void ClearSRAM(void)
{
    rp ram = ram_at(RAM_BASE);
    if (RULE(RULE_SEASON)) { season_clear_sram(); return; }   /* (season: all $8000 zero, the default rosters: mods/season/season_sram.c) */
    ram_fill(ram, 0, 0x2000);
    w8(ram, RAM_OFF_sramcleared, 0xFF);
    WriteSRAM(0, 0x2000, RAM_BASE);
    w8(ram, 0, 1);
    WriteSRAM(1, 1, RAM_BASE);
    MakeSRAMChecksum();
}

/* sram94.asm:WriteSRAM. d0 = first save RAM byte, d1 = count, a0 = source (each byte written as
 * the low byte of a word). */
void WriteSRAM(uint32_t at, uint32_t count, uint32_t src)
{
    uint16_t off = (uint16_t)(at << 1);
    uint32_t p = src;
    if (RULE(RULE_SEASON)) {                              /* (season: d0.l, the save past $4000 bytes) */
        for (uint32_t o = at << 1, k = 0; k < count; k++, o += 2) sram_write16(o, m8(p++));
        return;
    }
    uint16_t n = (uint16_t)(count - 1);
    do { sram_write16((uint32_t)(int16_t)off, m8(p++)); off += 2; } while (n-- != 0);
}

/* sram94.asm:MakeSRAMChecksum. Read all of save RAM to M68K_RAM, put the byte sum of bytes
 * 0-$1FFD in byte $1FFF and its complement in $1FFE, and write those two back. */
void MakeSRAMChecksum(void)
{
    if (RULE(RULE_SEASON)) { season_sram_checksum(); return; }   /* (season: summed in the save RAM itself: mods/season/season_sram.c) */
    ReadSRAM(0, 0x2000, RAM_BASE);
    rp ram = ram_at(RAM_BASE);
    uint8_t sum = 0;
    for (int i = 0; i < 0x1FFE; i++) sum = (uint8_t)(sum + r8(ram, i));
    w8(ram, 0x1FFF, sum);
    w8(ram, 0x1FFE, (uint8_t)~sum);
    WriteSRAM(0x1FFE, 2, RAM_BASE + 0x1FFE);
}

/* sram94.asm:ReadSRAM. d0 = first save RAM byte, d1 = count, a0 = destination. */
void ReadSRAM(uint32_t at, uint32_t count, uint32_t dst)
{
    uint16_t off = (uint16_t)(at << 1);
    rp p = ram_at(dst);
    if (RULE(RULE_SEASON)) {                              /* (season: d0.l) */
        for (uint32_t o = at << 1, k = 0; k < count; k++, o += 2) w8_next(&p, sram_read8(o + 1));
        return;
    }
    uint16_t n = (uint16_t)(count - 1);
    do { w8_next(&p, sram_read8((uint32_t)(int16_t)off + 1)); off += 2; } while (n-- != 0);
}

/* sram94.asm:KeepRetailSave (SEASON=1). The copy's low $2000 bytes still carry a cartridge's checksum: keep its records, move the
 * $100 bytes of line data from $1EF6 to the season's place (SRLineData), zero the season's part from SRSeasonHeader to it, write all
 * $8000 back with the season's checksum; ValidSRAM 0. Else ValidSRAM -1. */
void KeepRetailSave(void)
{
    if (sum_bad(0x2000)) { ST_W(g.ValidSRAM); return; }
    rp ram = ram_at(RAM_BASE);
    if (SEASON_SAVE > SEASON_MIRROR) {                    /* (a 64 KB save: the line data past work RAM's copy, written to save RAM itself) */
        uint32_t ld = SEASON_LINEDATA;
        for (int i = 0; i < 0x100; i++) sram_write16((ld + (uint32_t)i) * 2, r8(ram, 0x1EF6 + i));
        ram_fill(rp_add(ram, 0xE22), 0, SEASON_MIRROR - 0xE22);
        WriteSRAM(0, SEASON_MIRROR, RAM_BASE);
        for (uint32_t o = SEASON_MIRROR; o < ld; o++) sram_write16(o * 2, 0);
        MakeSRAMChecksum();
        g.ValidSRAM = 0;
        return;
    }
    for (int i = 0; i < 0x100; i++) w8(ram, SEASON_LINEDATA + i, r8(ram, 0x1EF6 + i));
    ram_fill(rp_add(ram, 0xE22), 0, SEASON_LINEDATA - 0xE22);   /* (SRSeasonHeader .. SRLineData) */
    WriteSRAM(0, SEASON_SAVE, RAM_BASE);
    MakeSRAMChecksum();
    g.ValidSRAM = 0;
}
