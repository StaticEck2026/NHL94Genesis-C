# Stick saves count as shots

- The NHL 94 Genesis ROM's mod: nose4webstickshots.
- Game page: the NOSE4Web pages (FIX_STICKSHOTS). src/ calls it at one line from collide.c checkpuckcoll; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `stickshots.c`: NOSE4Web's stick shots (FIX_STICKSHOTS; the ROM's nose4webstickshots mod): checkpuckcoll (collide.c), the puck off a
