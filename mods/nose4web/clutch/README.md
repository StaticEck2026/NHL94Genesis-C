# Clutch time

- The NHL 94 Genesis ROM's mod: nose4webclutch.
- Game page: the NOSE4Web pages (RULE_N4W_CLUTCH). src/ calls it at one line from crowd.c AttributeCalc; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `clutch.c`: NOSE4Web's clutch time (RULE_N4W_CLUTCH; the ROM's nose4webclutch mod): AttributeCalc (crowd.c).
