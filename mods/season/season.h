/* Season mode (src/rules.h RULE_SEASON): the SEASON=1 ROM's season code (mods/season/season_gen.c) run by the port, and the
 * places the cartridge's code calls it (NHL94Genesis src: the IF SEASON=1 blocks). */
#pragma once
#include <stdint.h>
#include "season_cpu.h"

/* run the season routine at addr (season_gen.h SX_<name>) from the port's C: in, the registers it takes (NULL: as
 * they are); out, the registers it leaves (NULL: not wanted). The registers of season code running underneath are
 * kept. */
void season_enter(uint32_t addr, const season_cpu *in, season_cpu *out);
/* an extension's places in the season's code (tools/season/season_xlat.py EXT_AT): native/main.c sets it to native/ext.h ext_season_at */
extern void (*season_ext_hook)(uint32_t routine, int at_return);
uint32_t season_mark(void);                          /* (SRSeasonMark in the league's save RAM map) */
/* buttons the season's next pad read (its ProcessInputWithRepeat) takes as pressed, then 0: an extension's, at one of its places (a pad
 * wait answered for the player: a screen it does not show) */
extern uint16_t season_press_once;
extern int season_league;                             /* (26: the cartridge's teams; 32: a roster set's, the LEAGUE=32 translation) */
int season_addr(uint32_t a);                          /* (an address of either translation) */
uint32_t season_sx(uint32_t sx);
/* a save RAM place or size of the league's (with season_equ_gen.h and season32_gen.h): SQL(SRLines) */
#define SQL(n) (season_league == 32 ? SQ32_##n : SQ_##n)                      /* (a first-translation SX_ / SD_ address in the league's translation) */
const uint8_t *season_teams_far(uint32_t a);          /* (mods/season/season_teams.c: TeamList and its records from the roster set) */
void season_teams_power_on(void);
int season_format_ok(void);                           /* (mods/season/season_teams.c: the roster set's format reads) */
const char *season_conf_name(int c);                 /* (the league's conference / division names, standings order; NULL none) */
const char *season_div_name(int g);
/* (mods/season/season_calart.c: the calendar's opponents (month_names 0) or month names drawn again for frames texts in the
 * source art's letters, as a .map.jim in out; its size, 0 if it cannot) */
uint32_t calart_make(int month_names, const uint8_t *src, uint32_t n, const char *const *text, unsigned frames,
                     uint8_t *out, uint32_t room);
void season_jsr(uint32_t addr);                     /* (from season context: a jsr with S as it is) */
int season_vblank(uint32_t addr);                    /* VBint at a season address: run it, 1; else 0 */
void season_reset(void);                             /* (Opening2: the 68000's stack starts again) */
void season_poll_wait(void);
/* the NHL 95 ROM (native/rom95g.c) for the pictures; the bytes of a picture at its season address (NULL: none) */
void season_rom95(const uint8_t *rom, uint32_t size);
const uint8_t *season_rom95_bytes(uint32_t off, uint32_t n);
const uint8_t *season_pic_bytes(uint32_t addr);
const uint8_t *season_far(uint32_t addr);
extern const uint8_t *(*season_rom95_hook)(uint32_t *size);   /* (set by the host: the NHL 95 ROM image) */
