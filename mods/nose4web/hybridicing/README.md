# Hybrid icing

- The NHL 94 Genesis ROM's mod: nose4webhybridicing.
- Game page: the NOSE4Web pages (FIX_HYBRIDICING). src/ calls it at one line from logic.c (the icing check); off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `hybridicing.c`: NOSE4Web's hybrid icing (FIX_HYBRIDICING, a league rule; the ROM's nose4webhybridicing mod): logic.c's icing check calls
