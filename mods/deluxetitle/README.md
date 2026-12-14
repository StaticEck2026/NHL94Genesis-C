# NHL 94 Deluxe Edition title

- The NHL 94 Genesis ROM's mod: deluxetitle.
- Title page row: Deluxe Edition (on in Recommended). Host side only: it draws the Deluxe Edition title over the game's picture and gives the title its credits pages (src/title.c's title_credits_hook and title_strip_hook), so it lives in `host/` and is built as native/ is (no game routine of its own).
- Its art is read at run time from the deluxe-title folder beside the program, or DELUXE_TITLE_DIR (not in this repo).

## Files

- `host/deluxetitle.c`: the title in full colour (299 x 224 in 4:3, 398 x 224 in 16:9), the 1993-94 credits strip, and the credits pages from the mods that are on.
- `host/deluxetitle.h`: its calls for the Title page row, the frontend and main.c.
