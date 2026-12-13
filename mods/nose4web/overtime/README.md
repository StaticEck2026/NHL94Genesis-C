# Overtime

- The NHL 94 Genesis ROM's mod: nose4webovertime.
- Game page: the NOSE4Web pages (RULE_N4W_OT_SKATERS, RULE_LEAGUE_OT). src/ calls it at one line from penalty.c, hockey.c; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `overtime.c`: NOSE4Web's overtime skaters (RULE_N4W_OT_SKATERS, and the league's RULE_LEAGUE_OT; the ROM's nose4webovertime mod):
