# White ice

- The NHL 94 Genesis ROM's mod: ice-white.
- Game page row: White ice. Host side only: it draws over the game's picture, so it lives in `host/` and is built as native/ is (no game routine of its own).

## Files

- `host/whiteice.c`: White ice option. The cartridge draws the rink in one pale cyan ($EE8) with a lighter sheen ($EEC);
- `host/whiteice.h`: White ice: the cartridge's pale cyan rink drawn white, as on the PC games (mods/ice-white/host/whiteice.c).
