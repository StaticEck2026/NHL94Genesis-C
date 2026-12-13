# Sega CD team colours

- The NHL 94 Genesis ROM's mod: segacd-colours.
- Game page: the Sega CD pages (RULE_CD_COLOURS). src/ calls it at one line from setup.c (team palettes); off, nothing here runs, and `make VANILLA=1` leaves it out.

## Files

- `colours.c`: The Sega CD's uniform colours (RULE_CD_COLOURS; the ROM's segacd-colours mod): setup.c's team palettes, HFD's home and
