# Vanilla

"Vanilla" means the level of change of the NHL94PC and NHL95PC SDL2 ports: the game's own code does exactly
what the original did, and only the host around it is new. Those ports run the retail code unchanged
("Nothing of the game is changed or patched"); this C port replaces the CPU, so the same promise is checked by
the frame hashes instead.

| Allowed (host) | Not in the vanilla game |
|---|---|
| Window, scaling, aspect, filters, fullscreen | Changes to game rules, rosters, teams, art or text |
| Settings file, key and pad bindings, controller setup | New items inside the game's own menus |
| Screenshots, audio capture, an FPS display | Fixing the original's bugs (the weight bug stays) |
| Fast-forward or pause as host keys | A speed other than the original's as the default |
| A headless runner, scripted input | Anything that changes `test` hashes without Abdul's approval |

Speed (decided 2026-11-03): the cartridge's slowdown is an **option, off by default**. Without it every pass of
the game loop takes one vblank (Smooth); with it a CPU cost model decides how many vblanks a pass takes, as the
cartridge does.

## The layers

| Folder | What | In `make VANILLA=1` |
|---|---|---|
| `src/` | the cartridge's game, routine for routine (lockstep against the cartridge) | yes |
| `mods/` | customizations that run inside the game and change play, one folder a mod named after the NHL 94 Genesis ROM's mod (`mods/fight/`, `mods/moves/`, a family's in `mods/nose4web/<name>/`; mods/README.md lists them); `mods/cartridge.c` holds the cartridge's behaviour for every hook an extension can fill, docs/EXTENSIONS.md) | no: `native/vanilla/mods.c` stands in with the cartridge's own behaviour (its `host/` folders are built, as native/ is) |
| `native/` | the host: window, sound, menus, netplay, and its own extras with no ROM mod (box, widescreen, square pixels); a mod's host side is in `mods/<name>/host/`, built as native/ is | yes (host), with `native/vanilla/stubs.c` for rules, roster sets, states and netplay |

`src/` reaches `mods/` only through the declarations in `src/game.h` and `src/rules.h`, and every such call is a
place where the cartridge does nothing or the original thing (`native/vanilla/mods.c` says which). Each such call is
one line under the mod's `RULE()` or `FIX()`; a piece of a routine taken out to its mod is `MOD_HOOK` (no routine of its
own for lockstep or the Original speed clock), and `tools/check_hooks.py` fails on a rule's branch in src/ longer than
three lines. With every option
off the default build plays as the vanilla one: `make lockstep` and `make lockstep-vanilla` both pass the cartridge's
vectors.

## Where this repository stands

* The game code (`src/`) is the original path when the rules are Classic (the default) and the rosters are the
  cartridge's (the default). The rule and roster hooks stay in the code but do nothing then.
* Host extras beyond vanilla: game rules, roster sets, save states and rewind, rollback netplay, the GIF replay.
  They are opt-in. **`make VANILLA=1 nhl94`** builds `build/nhl94-vanilla` without them: native/rules.c, rosters.c,
  romsrc.c, art.c, banner.c, ratings.c, state.c and net.c are left out, and `native/vanilla/stubs.c` stands in for
  them (the original's rules, the cartridge's teams, no pages, a plain error for the options that need them).
  `src/` is the same code in both builds. Gate: the lockstep vectors pass on it against the cartridge (2026-11-04: 20 of 20).
* **`tools/check_vanilla.sh`** (CI, smoke.yml): `src/` includes no host header and reads no setting, and
  `make VANILLA=1 nhl94` builds, and no rule's branch in `src/` holds a mod's body (`tools/check_hooks.py`).
* Slowdown: an option, off by default (`--original` / `--speed original`, or the window's Speed page
  / `game.speed` in settings.ini). Smooth (the default) is one vblank a pass; Original uses a 68k
  cost model so a pass can take extra vblanks (`native/costs.inc`, fitted from lockstep traces).
  `--lockstep --original` is allowed (E6 parked: play hashes still fail; Smooth still resyncs).
  The overclock slider is not this unit.
