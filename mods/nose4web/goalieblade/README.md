# Bottom goalie's stick fix

- The NHL 94 Genesis ROM's mod: nose4webgoalieblade.
- Game page: the NOSE4Web pages (FIX_GOALIEBLADE). src/ calls it at one line from logic.c GetHot; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `goalieblade.c`: NOSE4Web's goalie blade (FIX_GOALIEBLADE; the ROM's nose4webgoalieblade mod): GetHot (logic.c).
