# Short-handed lineup fix

- The NHL 94 Genesis ROM's mod: nose4webshorthanded.
- Game page: the NOSE4Web pages (FIX_SHORTHANDED). src/ calls it at one line from collide.c setpersonel; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `shorthanded.c`: NOSE4Web's shorthanded fix (FIX_SHORTHANDED; the ROM's nose4webshorthanded mod): setpersonel's search (collide.c);
