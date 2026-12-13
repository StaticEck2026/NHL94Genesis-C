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
| [cpu/](cpu/) | cpu | CPU opponent |
| [expansion/](expansion/) | expansion (centre ice) | Centre ice crest |
| [extrabuttons/](extrabuttons/) | none (native port only) | Extra buttons |
| [fight/](fight/) | fight | Fighting |
| [fourlines/](fourlines/) | fourlines | Lines |
| [moves/](moves/) | fakeshot, droppass, shotblock | Fake shot, Drop pass, Shot blocking |
| [nose4web/greenfan/](nose4web/greenfan/) | nose4webgreenfan | NOSE4Web: fan in green |
| [pcsprites/](pcsprites/) | pcsprites | PC player sprites, Face-off close-up |
| [scorebox92/](scorebox92/) | scorebox92 | Score box |
| [season/](season/) | season | Season mode |
| [ticker/](ticker/) | ticker | Ticker highlights |

`pc-sprite-gaps/` is data (PC-style pictures for the frames NHL 95 PC has none of), read by the ROM's pcsprites tools.
