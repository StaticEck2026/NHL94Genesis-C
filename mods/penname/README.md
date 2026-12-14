# Long names fit the penalty line (RULE_PENNAME)

The NHL 94 Genesis ROM's `penname` mod. When a penalty is called, the scoreboard's message line shows the penalized
player's "NN First Last" centred on column $11, and the game blanks only the 22 columns 5 to 26 before each print. A
roster set's name longer than 22 characters ran past the frame and left letters behind. With the rule a name that does
not fit is shortened as NHL 95 PC does: "NN First Last", else "NN F. Last", else "NN Last", else "NN Last" cut to 22.
The cartridge's own names all fit and show as before.

- Game page row: Scoreboard and presentation > Long names fit the penalty line (off in Cartridge and Sega CD, on in Recommended).
- Headless: `--rule pen_name=1`.
- `src/penalty.c` `UpdatePA` calls `penname_fit()` in place of `GetPlayerName()` under `RULE(RULE_PENNAME)`; off is the
  cartridge's (`native/vanilla/mods.c`).
