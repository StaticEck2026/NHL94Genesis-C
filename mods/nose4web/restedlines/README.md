# Computer's most rested line

- The NHL 94 Genesis ROM's mod: nose4webrestedlines.
- Game page: the NOSE4Web pages (RULE_N4W_RESTED_LINES). src/ calls it at one line from logic.c CompLine; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `restedlines.c`: NOSE4Web's rested lines (RULE_N4W_RESTED_LINES; the ROM's nose4webrestedlines mod): CompLine (logic.c) at even strength.
