# Mods

The customizations that run inside the game, each in a folder of its own, named after the NHL 94 Genesis ROM's mod
that does the same on a real cartridge (NHL94Genesis `mods/`): a family's mods in a family folder, as the ROM has
`mods/nose4web/<name>/`. Each folder has a README: what it does, the ROM's mod, the Game page row and its files.

`src/` (the cartridge's game) reaches a mod only through `src/rules.h` and `src/game.h`, and with every row off the game
is the cartridge's: `make VANILLA=1` leaves these folders out and `native/vanilla/mods.c` stands in (docs/VANILLA.md).
`cartridge.c` is not a mod: the cartridge's answers to the hooks an extension may fill (docs/EXTENSIONS.md).

| Folder | ROM mod | Game page row |
| --- | --- | --- |
| [arenas/](arenas/) | arenas | Arena rinks |
| [bench-floor/](bench-floor/) | bench-floor | Bench and box floors |
| [benchstaff/](benchstaff/) | benchstaff | Bench staff |
| [colourcards/](colourcards/) | colourcards | Player photos: colour |
| [cpu/](cpu/) | cpu | CPU opponent |
| [difficulty/](difficulty/) | difficulty | Difficulty, Catch-up, Auto level, Referee leans, the Custom pages |
| [expansion/](expansion/) | expansion (centre ice) | Centre ice crest |
| [fadehold/](fadehold/) | fadehold | Black until the face-off is drawn |
| [matchupsync/](matchupsync/) | matchupsync | Matchup pictures without colour flashes |
| [penname/](penname/) | penname | Long names fit the penalty line and goal box |
| [extrabuttons/](extrabuttons/) | none (native port only) | Extra buttons |
| [fight/](fight/) | fight | Fighting |
| [fourlines/](fourlines/) | fourlines | Lines |
| [ice-white/](ice-white/) | ice-white | White ice |
| [moves/](moves/) | fakeshot, droppass, shotblock | Fake shot, Drop pass, Shot blocking |
| [nose4web/choppyice/](nose4web/choppyice/) | nose4webchoppyice | NOSE4Web: Choppy ice |
| [nose4web/clutch/](nose4web/clutch/) | nose4webclutch | NOSE4Web: Clutch time |
| [nose4web/fodots/](nose4web/fodots/) | nose4webfodots | NOSE4Web: Faceoffs on the dots |
| [nose4web/goalieblade/](nose4web/goalieblade/) | nose4webgoalieblade | NOSE4Web: Bottom goalie's stick fix |
| [nose4web/greenfan/](nose4web/greenfan/) | nose4webgreenfan | NOSE4Web: fan in green |
| [nose4web/hitenergy/](nose4web/hitenergy/) | nose4webhitenergy | NOSE4Web: Energy lost to hits |
| [nose4web/hybridicing/](nose4web/hybridicing/) | nose4webhybridicing | NOSE4Web: Hybrid icing |
| [nose4web/organ/](nose4web/organ/) | nose4weborgan | NOSE4Web: Organ music after a pause |
| [nose4web/overtime/](nose4web/overtime/) | nose4webovertime | NOSE4Web: Overtime |
| [nose4web/referees/](nose4web/referees/) | nose4webreferees | NOSE4Web: Referees |
| [nose4web/restedlines/](nose4web/restedlines/) | nose4webrestedlines | NOSE4Web: Computer's most rested line |
| [nose4web/rocketpass/](nose4web/rocketpass/) | nose4webrocketpass | NOSE4Web: Rocket pass fix |
| [nose4web/shootoutinj/](nose4web/shootoutinj/) | nose4webshootoutinj | NOSE4Web: Injured sit out the shootout |
| [nose4web/shorthanded/](nose4web/shorthanded/) | nose4webshorthanded | NOSE4Web: Short-handed lineup fix |
| [nose4web/stickshots/](nose4web/stickshots/) | nose4webstickshots | NOSE4Web: Stick saves count as shots |
| [pcsprites/](pcsprites/) | pcsprites | PC player sprites, Face-off close-up |
| [rink-art/](rink-art/) | rink-art (rink-solid, rink-modern) | Rink lines |
| [scorebox92/](scorebox92/) | scorebox92 | Score box |
| [season/](season/) | season | Season mode |
| [segacd/colours/](segacd/colours/) | segacd-colours | Sega CD team colours |
| [segacd/psbox/](segacd/psbox/) | segacd-psbox | Sega CD penalty-shot box |
| [segacd/host/](segacd/README.md) | segacd (the disc's songs, sounds, screens, photos, cards, movie) | the Sega CD rows |
| [ticker/](ticker/) | ticker | Ticker highlights |

A mod's host side (what it draws over the game's picture, the sounds and files it reads; no game routine of its own) is
in its `host/` folder, built as native/ is: `fight/host/`, `pcsprites/host/`, `scorebox92/host/`, `segacd/host/`, and the
picture-only mods above. What has no ROM mod (widescreen, square pixels, the sound limit, skin tones, full-colour logos,
the box) is the host's own and stays in native/.

`nose4web/values.c` holds the NOSE4Web number rows' values (src/rules.h N4W(), the ROM's `mods/nose4web/values.js`).

src/ calls a mod at one line, under its `RULE()` or `FIX()`; a piece of a game routine taken out to its mod is marked
`MOD_HOOK` (src/rules.h), so lockstep and the Original speed clock still see the routine that calls it.
`tools/check_hooks.py` (run by `tools/check_vanilla.sh` in CI) fails when a rule's branch in src/ grows past three lines.
The NOSE4Web and Sega CD fixes that are still one-line changes inside a routine (a different constant, a swapped compare)
stay where they are, marked by their `FIX()` or `RULE()`.

`pc-sprite-gaps/` is data (PC-style pictures for the frames NHL 95 PC has none of), read by the ROM's pcsprites tools.
