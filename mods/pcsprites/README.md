# PC player sprites

The players in NHL 95 PC's pictures, from the same data the ROM's pcsprites mod builds.

- The NHL 94 Genesis ROM's mod: pcsprites.
- Game page row: PC player sprites (RULE_PCSPRITES, RULE_FACEOFF_PC). Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `pcsprites.c`: RULE_PCSPRITES: the players in NHL 95 PC's pictures, as the NHL 94 Genesis ROM's pcsprites mod draws them (NHL94Genesis
- `host/pcsprites.c`: RULE_PCSPRITES's host side (mods/pcsprites/pcsprites.c draws): where its data is, and the bus window it serves to the VDP's DMA.
