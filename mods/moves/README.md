# Fake shot, Drop pass, Shot blocking

NHL 95's moves: moves.c, their animations in the cartridge's format (anims.c, anims.h) and the PC sprites' hot spots (pccoord.h).

- The NHL 94 Genesis ROM's mod: fakeshot, droppass, shotblock.
- Game page row: Fake shot, Drop pass, Shot blocking (RULE_FAKESHOT, RULE_DROPPASS, RULE_SHOTBLOCK). Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `anims.c`: The animations of mods/moves/moves.c, in the 94 cartridge's SPAlist format (8 direction offsets from the table, an attribute word, then
- `anims.h`: The animations of mods/moves/moves.c, built in mods/moves/anims.c: each is SPA MOD_SPA + its number * MA_STRIDE (src/rules.h). The numbers
- `moves.c`: NHL 95's moves in the 94 game: the fake shot and the drop pass (src/rules.h RULE_FAKESHOT, RULE_DROPPASS: 1 NHL 95 Genesis's), and
- `pccoord.h`: NHL 95 PC's rink on the cartridge's. The PC's is 0A0h across to the boards and 108h long to the end boards, with its goal line
