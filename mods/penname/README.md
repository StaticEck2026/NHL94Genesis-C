# Long names fit the penalty line and goal box (RULE_PENNAME)

The NHL 94 Genesis ROM's `penname` mod. When a penalty is called, the scoreboard's message line shows the penalized
player's "NN First Last" centred on column $11, and the game blanks only the 22 columns 5 to 26 before each print. A
roster set's name longer than 22 characters ran past the frame and left letters behind. With the rule a name that does
not fit is shortened as NHL 95 PC does: "NN First Last", else "NN F. Last", else "NN Last", else "NN Last" cut to 22.
The cartridge's own names all fit and show as before.

- Game page row: Scoreboard and presentation > Long names fit the penalty line and goal box (off in Cartridge and Sega CD, on in Recommended).
- Headless: `--rule pen_name=1`.
- `src/penalty.c` `UpdatePA` calls `penname_fit()` in place of `GetPlayerName()` under `RULE(RULE_PENNAME)`; off is the
  cartridge's (`native/vanilla/mods.c`).

## The goal box (2026-12-14)

`ShowGoalBox` prints each line as `FormatPlayerName`'s "NN Last" and then " (N)", the goals or assists this game, from
column $C to the frame at $1D (17 columns). A roster set's long last name ran over the frame ("97 Nugent-Hopkins (1)").
With the rule `penname_goal` keeps "NN Last" to 12 characters (17 less " (NN)"), the last name cut and ended with a full
stop ("97 Nugent-H. (1)"), as the ROM's `GoalNameFit`. Names that fit print as before. `src/setup.c` `ShowGoalBox` calls
it in place of `FormatPlayerName` for the scorer and both assists under `RULE(RULE_PENNAME)`.
