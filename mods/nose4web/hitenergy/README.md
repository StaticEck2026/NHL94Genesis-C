# Energy lost to hits

- The NHL 94 Genesis ROM's mod: nose4webhitenergy.
- Game page: the NOSE4Web pages (RULE_N4W_HIT_ENERGY, RULE_N4W_HOLD_ENERGY). src/ calls it at one line from collide.c (holds and knockdowns); off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `hitenergy.c`: NOSE4Web's energy lost to hits (RULE_N4W_HIT_ENERGY, RULE_N4W_HOLD_ENERGY; the ROM's nose4webhitenergy mod): collide.c's
