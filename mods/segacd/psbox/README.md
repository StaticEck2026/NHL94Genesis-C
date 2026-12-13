# Sega CD penalty-shot box

- The NHL 94 Genesis ROM's mod: segacd-psbox.
- Game page: the Sega CD pages (RULE_CD_PSBOX). src/ calls it at one line from logic.c doinput; off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `psbox.c`: The Sega CD's penalty-shot box (RULE_CD_PSBOX; the ROM's segacd-psbox mod): doinput (logic.c) while the box is up.
