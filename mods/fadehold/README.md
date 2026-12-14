# Black until the face-off is drawn

The screen stays black at a face-off until the rink and its players are drawn, then fades in.

- The NHL 94 Genesis ROM's mod: fadehold.
- Game page row: Black until the face-off is drawn (RULE_FADEHOLD), on in Recommended. Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `fadehold.c`: RULE_FADEHOLD: puckfaceoff2's fade start held (`fadehold_start`) and counted down in the vblank (`fadehold_vblank`), as the ROM's FadeHold and FadeHoldVB.
