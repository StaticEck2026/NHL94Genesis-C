# Colour player photos

- The NHL 94 Genesis ROM's mod: colourcards.
- Game page row: Player photos: colour. Host side only: it draws over the game's picture, so it lives in `host/` and is built as native/ is (no game routine of its own).

## Files

- `host/cardcolor.c`: Colour player photos (cardcolor.h). The cartridge's 48 x 48 grey photos in colour, from the same
- `host/cardcolor.h`: Colour player photos (the Game page's "Colour player photos"): a player's grey picture on his card
- `host/cardcolor_xfer.c`: Colour player photos: reading the PC portraits and colouring a card (cardcolor_xfer.h). The steps are
- `host/cardcolor_xfer.h`: Colour player photos (cardcolor.c): the maths, with no SDL and nothing of the game in it, so a check
