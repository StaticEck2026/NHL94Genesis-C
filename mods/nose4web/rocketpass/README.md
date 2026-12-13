# Rocket pass fix

- The NHL 94 Genesis ROM's mod: nose4webrocketpass.
- Game page: the NOSE4Web pages (FIX_ROCKETPASS). src/ calls it at one line from logic.c passtoa0; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `rocketpass.c`: NOSE4Web's rocket pass fix (FIX_ROCKETPASS; the ROM's nose4webrocketpass mod): passtoa0 (logic.c) asks pass_time64.
