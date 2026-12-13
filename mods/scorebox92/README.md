# Score box

NHL 92's score box: the teams' logos in place of their names.

- The NHL 94 Genesis ROM's mod: scorebox92.
- Game page row: Score box (RULE_SCORE92). Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `scorebox92.c`: RULE_SCORE92: NHL 92's score box, as the NHL 94 Genesis ROM's scorebox92 mod has it. The cartridge's squared frame stays (8 x 5
- `host/scorebox92.c`: The NHL 92 score box's logos (RULE_SCORE92, mods/scorebox92/scorebox92.c draws them): a team's logo made 16 x 16, full colour over black,
