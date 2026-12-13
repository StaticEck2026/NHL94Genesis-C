# CPU opponent

A computer team that decides better (Original, Sharp, Human-like): only its decisions change, through the cpu_ext hooks.

- The NHL 94 Genesis ROM's mod: cpu.
- Game page row: CPU opponent (RULE_CPU). Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `cpu.c`: The CPU opponent row (RULE_CPU: Original, Sharp, Human-like; an extension may add Custom, whose choices are RULE_CPU_REACT ..
