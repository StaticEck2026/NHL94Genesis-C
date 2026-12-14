# Coach and backup goalie on the bench

- The NHL 94 Genesis ROM's mod: benchstaff.
- Game page row: Bench staff (the coach's half; the backup goalie is the PC sprites'). Host side only: it draws over the game's picture, so it lives in `host/` and is built as native/ is (no game routine of its own).

## Files

- `host/benchstaff.c`: Coach and backup goalie (RULE_BENCHSTAFF), the coach's half: the NHL 94 Genesis ROM's benchstaff mod (NHL94Genesis
- `host/benchstaff.h`: Coach and backup goalie (RULE_BENCHSTAFF): the coach behind each bench, on the finished picture (mods/benchstaff/host/benchstaff.c).
