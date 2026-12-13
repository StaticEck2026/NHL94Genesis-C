# Extra buttons

Buttons beyond A, B, C and Start, each doing at once what the cartridge does with a hold or a menu (take the goalie, line A/B/C).

- The NHL 94 Genesis ROM's mod: none (native port only).
- Game page row: Extra buttons (RULE_PAD_EXTRA). Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `padx.c`: Extra buttons (src/rules.h RULE_PAD_EXTRA): buttons a player can map beyond the Genesis pad's A, B, C and Start, each doing at once
