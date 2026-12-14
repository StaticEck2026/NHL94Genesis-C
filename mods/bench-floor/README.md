# Bench and box floors

- The NHL 94 Genesis ROM's mod: bench-floor.
- Game page row: Bench and box floors. Host side only: it draws over the game's picture, so it lives in `host/` and is built as native/ is (no game routine of its own).

## Files

- `host/benchfloor.c`: Bench and box floors option. The cartridge leaves the floors of its benches, its penalty boxes and the timekeeper's
- `host/benchfloor.h`: Bench and box floors: the cartridge's benches and penalty boxes drawn with NHL 95 PC's grey floors (mods/bench-floor/host/benchfloor.c).
