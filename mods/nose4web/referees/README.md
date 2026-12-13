# Referees

- The NHL 94 Genesis ROM's mod: nose4webreferees.
- Game page: the NOSE4Web pages (RULE_N4W_REFEREES). src/ calls it at one line from collide.c (goalie interference); off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `referees.c`: NOSE4Web's referees (RULE_N4W_REFEREES; the ROM's nose4webreferees mod): collide.c's goalie interference asks it.
