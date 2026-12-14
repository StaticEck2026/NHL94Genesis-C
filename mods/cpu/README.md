# CPU opponent

A computer team that decides better (Original, Sharp, Human-like): only its decisions change, through the cpu_ext hooks.

- The NHL 94 Genesis ROM's mod: cpu.
- Game page row: CPU opponent (RULE_CPU). Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).
- The difficulty mod (`mods/difficulty`): with this row Original, its Difficulty step 1 and up play Human-like; step 9 and up pull the
  goalie 30 seconds earlier.
- The bench: `--cpu-bench T [--cpu-bench-seed N]` (headless) plays both teams by the computer, team T (1 home, 2 visitors) the one
  the rows play for, and prints each period's score and shots (and an overtime goal's).

## Files

- `cpu.c`: The CPU opponent row (RULE_CPU: Original, Sharp, Human-like; an extension may add Custom, whose choices are RULE_CPU_REACT ..
