# Sega CD

The NHL 94 Sega CD disc's differences, each named as the NHL 94 Genesis ROM's `mods/segacd/<name>/` mod.

| Folder | ROM mod | Game page row |
| --- | --- | --- |
| [colours/](colours/) | segacd-colours | Sega CD team colours |
| [psbox/](psbox/) | segacd-psbox | Sega CD penalty-shot box |

The other Sega CD fixes are one-line changes inside a routine (src/rules.h RULE_CD_*), marked where they are.

## host/

The disc's own sound and pictures beside the cartridge game (they read the player's own disc, nothing of it is here),
built as native/ is:

- `host/segacd.c`: The Sega CD disc's sound beside the cartridge game: its CD audio tracks for the songs (the
- `host/segacd.h`: The Sega CD disc's music and crowd bed beside the cartridge game (mods/segacd/host/segacd.c).
- `host/segacd_career.c`: The Sega CD's player and team cards (the Game page's "Career stats"): B on a card opens the disc's own card screen,
- `host/segacd_film.c`: The Sega CD's movies (.SEG on the disc: HOCKEY.SEG the intro, GOAL / HIT / STNLY / THNDR the
- `host/segacd_movie.c`: The Sega CD's intro movie in the window (the Game page's "Intro movie"): HOCKEY.SEG played as an
- `host/segacd_photos.c`: The Sega CD's player photos on the player cards (the Game page's "Player photos"): the disc's
- `host/segacd_pics.c`: The Sega CD disc's opening screens as pictures (mods/segacd/host/segacd.c draws them over the
- `host/segacd_sfx.c`: The Sega CD disc's sound effects (the Game page's "Sound effects" row): the disc's own, from
