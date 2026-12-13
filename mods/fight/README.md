# Fighting

NHL Hockey 93's fights (and NHL 92's, hybrid) in the 94 game.

- The NHL 94 Genesis ROM's mod: fight.
- Game page row: Fighting (RULE_FIGHT). Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `fight.c`: Fighting, from NHL Hockey 93 (NHLPA93Genesis logic93.asm / hockey93.asm: checkfight, SetInst, fightinput,
- `host/fight93.c`: NHL 93's fight frames from the player's own NHLPA Hockey 93 cartridge (fight93.h).
- `host/fight93.h`: NHL 93's fight frames from the player's own NHLPA Hockey 93 cartridge (mods/fight/host/fight93.c)
- `host/fightrate.c`: Fighting ratings for every skater (RULE_FIGHT_RATINGS: mods/fight/fight.c's fight_rating, docs/FIGHT_RATINGS.md).
- `host/fightrate.h`: Fighting ratings from NHLPA Hockey 93 and NHL 96 PC (RULE_FIGHT_RATINGS, mods/fight/host/fightrate.c, docs/FIGHT_RATINGS.md)
