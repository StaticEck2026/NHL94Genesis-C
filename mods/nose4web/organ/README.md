# Organ music after a pause

- The NHL 94 Genesis ROM's mod: nose4weborgan.
- Game page: the NOSE4Web pages (FIX_ORGAN). src/ calls it at one line from hockey.c Pausemode; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `organ.c`: NOSE4Web's organ fix (FIX_ORGAN; the ROM's nose4weborgan mod). hockey.c's Pausemode calls organ_keep and organ_back.
