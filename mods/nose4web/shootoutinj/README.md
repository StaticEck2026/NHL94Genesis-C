# Injured sit out the shootout

- The NHL 94 Genesis ROM's mod: nose4webshootoutinj.
- Game page: the NOSE4Web pages (RULE_N4W_SHOOTOUT_INJ). src/ calls it at one line from shootout.c (the shooter list); off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `shootoutinj.c`: NOSE4Web's injured sit out of the shootout (RULE_N4W_SHOOTOUT_INJ; the ROM's nose4webshootoutinj mod, N4WSoHealthy):
