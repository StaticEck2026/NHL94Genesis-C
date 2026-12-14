/* ROM data access. The game's graphics, sound, text and tables are read from the user's ROM at
 * run time, by their 68k address (the asm rebuild's symbols); nothing is extracted into the
 * repository. */
#pragma once
#include <stdint.h>
#define ROM_SIZE 0x100000u                                /* the retail cartridge: 1 MB */
extern const uint8_t *rom_cart;          /* the cartridge */
/* a roster set's own art (native/rosters.c), in the cartridge's formats, at the numbers the game reads
 * it by: from the cartridge's end (ROM_SIZE) to rom_limit; NULL, and rom_limit ROM_SIZE, with
 * the cartridge's roster set or a roster set whose art is all the cartridge's */
extern const uint8_t *rom_art;
extern uint32_t rom_limit;
int rom_load(const char *path);
__attribute__((noreturn, cold)) void rom_bad_address(uint32_t addr);
/* past rom_limit: what the season code reads there (mods/season/season_rt.c season_far: its own data and NHL 95's pictures,
 * src/rules.h RULE_SEASON), else a stray pointer */
extern const uint8_t *(*rom_far_hook)(uint32_t addr);
extern const uint8_t *(*rom_far_hook2)(uint32_t addr);   /* (asked when the first has no byte there) */
__attribute__((cold)) const uint8_t *rom_far(uint32_t addr);
/* the port's own penalty data for $3E-$42 (src/penalty.c pen_addr, RULE_N4W_INJURY_NAMES): 3 entries of 32 bytes from here, as
 * PenDatarough2 with its own name (ttmm, String, the ref's frames) */
#define N4W_PEN_FAR 0xDF0000u
/* the host's title credits (title.c title_credits_hook: Strings as the cartridge's Credits / CreditsList) from here, at most
 * 16 KB: title_credits / title_credits_len */
#define TITLE_CREDITS_FAR 0xDE0000u
extern const uint8_t *title_credits;
extern uint32_t title_credits_len;
/* the byte at 68k address addr: the cartridge's, or a roster set's art past it (below rom_limit:
 * anything else is a stray pointer) */
static inline const uint8_t *rom_ptr(uint32_t addr)
{
    if (addr < ROM_SIZE) return rom_cart + addr;
    if (addr >= rom_limit) return rom_far(addr);
    return rom_art + (addr - ROM_SIZE);
}
uint32_t rom_find(uint32_t from, uint32_t to, const void *bytes, unsigned n);
