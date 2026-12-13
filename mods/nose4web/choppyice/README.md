# Choppy ice

- The NHL 94 Genesis ROM's mod: nose4webchoppyice.
- Game page: the NOSE4Web pages (RULE_N4W_CHOPPY_ICE). src/ calls it at one line from logic.c (the puck's glide); off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `choppyice.c`: NOSE4Web's choppy ice (RULE_N4W_CHOPPY_ICE; the ROM's nose4webchoppyice mod): logic.c's glide calls it for the puck.
