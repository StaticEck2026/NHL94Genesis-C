# Slapshot

> **NHL '94 credit:** Slapshot's reference program is the NHL '94 C port in this repository, built on
> [NHL94Genesis](https://github.com/abdulahmad/NHL94Genesis) by abdulahmad, with chaos, StaticEck, McMarkis
> (Mhopkinsinc) and Drezz, and special thanks to smozoma and kingraph. Keep this credit in anything
> derived from it, including the notes of games exported with the NHL '94 program.

Slapshot is a 2D game engine for macOS (Apple Silicon) that also builds and runs Sega Mega Drive / Genesis
programs: 68000 and Z80 assembly, C for the 68000, cartridge images, and C programs compiled for the host
that drive the console's hardware (NHL '94's C port runs this way). Mega Drive programs are scene
components: they show their picture in the scene, take input from the keyboard and gamepads, play through
the engine's mixer, and share variables with Lua scripts.

Everything the editor can do is also available to AI agents through a JSON command protocol.

## Contents

| | |
|---|---|
| Engine | Application loop, events, input, an ECS with scenes, prefabs and JSON scene files, a batched 2D renderer (sprites, sprite sheets and animation, palette-indexed textures with palette swapping, multi-layer tilemaps with scrolling, wrapping and priority, text, circles, lines, entity picking), pixel-perfect integer scaling with CRT and bloom post-processing, Box2D physics, a sandboxed Lua runtime and an audio mixer (miniaudio). |
| Mega Drive | MC68000 and Z80 cores, the VDP (mode 5, scanline renderer with raster effects, shadow/highlight, all scroll modes, sprite limits), YM2612 FM and SN76489 PSG on a master-clock time line, controller ports (3- and 6-button pads, EA 4 Way Play), save RAM, built-in 68000 and Z80 macro assemblers (asm68k/SNASM68K and vasm dialects), a C runtime for m68k GCC, hosted C programs, a debugger with breakpoints and save states. |
| Editor | Dear ImGui editor: hierarchy, inspectors for every component, viewport with gizmos and picking, content browser, console with a Lua prompt, tilemap painter, Mega Drive debugger (CPU registers, disassembly, memory, VDP tiles/planes/sprites/palettes, shared values), play/simulate/step, `.app` export. |
| Agents | `Slapshot-Editor --agent` (stdin/stdout) or `--agent-socket <path>` with `tools/slapshot_agent.py`; `help` lists every command. |

## Status

* Built and tested on Linux with the headless platform (software renderer): 600+ test cases, including
  differential tests of both CPUs against independent emulators, of both assemblers against GNU as and
  z80asm, exported apps launched as separate processes, and editor sessions driven through the protocol.
* **The macOS window, Metal renderer and ImGui Metal back end (`Slapshot/src/Platform/macOS`,
  `Platform/Metal`, `Slapshot-Editor/src/ImGui/MetalImGuiBackend.mm`) have not been compiled yet**: they
  were written without access to a Mac. Build them on macOS first; `SLAPSHOT_RENDERER=software` runs the
  tested software renderer in a macOS window if the Metal path needs fixing.
* NHL '94 links and starts as a hosted program; running it needs your own ROM (below). The tests that boot
  it are skipped when `SLAPSHOT_NHL94_ROM` is not set, and have not yet been run against a real ROM.

## Building

Requirements: CMake 3.24+, a C++20 compiler (Xcode 15+ on macOS), and optionally an m68k GCC
(`m68k-elf-gcc`) for C modules. Libraries are found on the system or downloaded at configure time (glm,
nlohmann/json, Lua 5.4, Box2D 2.4, stb, miniaudio, Dear ImGui, GLFW, doctest). Lua is always built from
source, as C++, so script errors unwind through the engine's bindings.

```bash
cmake -S slapshot -B slapshot/build -G Ninja -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build slapshot/build
```

```bash
ctest --test-dir slapshot/build --output-on-failure
```

Executables are in `slapshot/build/bin`: `Slapshot-Editor` and `Slapshot-Runtime`. On Linux only the
headless platform is available (`--headless`).

## Using the editor

On macOS:

```bash
slapshot/build/bin/Slapshot-Editor --project slapshot/Projects/FeatureTest/FeatureTest.ssproj
```

On Linux (no window; run the editor for 160 frames and save a screenshot of it):

```bash
slapshot/build/bin/Slapshot-Editor --headless --project slapshot/Projects/FeatureTest/FeatureTest.ssproj --frames 160 --screenshot editor.png
```

`Projects/FeatureTest` uses every component, the whole Lua API and three kinds of Mega Drive module; its
script checks them all from inside the running game when you press Play.

### For AI agents

```bash
slapshot/build/bin/Slapshot-Editor --headless --agent-socket /tmp/slapshot.sock &
```

```bash
python3 slapshot/tools/slapshot_agent.py --socket /tmp/slapshot.sock help
```

See `.claude/skills/slapshot-agent-editor` at the repository root for the workflow.

## Mega Drive modules

A module is a `.ssmd` file (or a bare `.asm`, `.c` or ROM file) referenced by a MegaDrive component:

```json
{
	"Module": "My Game",
	"Type": "Assembly",
	"Sources": ["main.asm"],
	"Z80Sources": ["sound.z80"],
	"Controllers": ["SixButton", "ThreeButton"],
	"Shared": { "score": { "Symbol": "Score", "Type": "U16" } }
}
```

* **Assembly**: assembled by Slapshot itself (Motorola syntax; asm68k/SNASM68K and vasm directives, macros,
  conditionals, `rs`, `obj`, `incbin`). Z80 sources are assembled first and can be `incbin`-ed.
* **C**: compiled with an m68k GCC and Slapshot's runtime (`Slapshot/Resources/MegaDrive/C/slapshot_md.h`:
  VDP, pads, PSG/YM helpers, interrupts, and 68000-safe multiply/divide).
* **Rom**: a cartridge image you supply; `"Rom": { "Environment": "VAR", "Path": "..." }` takes the path
  from an environment variable first.
* **Hosted**: a C program compiled into Slapshot that drives the emulated hardware (`HostedProgram.h`).

Shared values are readable and writable from Lua (`entity:GetMegaDrive():Read("score")`).

### NHL '94

Slapshot never includes the ROM. Supply your own dump of the 1 MB US/Europe cartridge (SHA-1
`7b1489ab501258133bf03e5f0892b77d04312580`):

```bash
export SLAPSHOT_NHL94_ROM=/path/to/nhl94.bin
```

`Projects/FeatureTest/Assets/MegaDrive/NHL94/NHL94.ssmd` runs it; enable the "NHL94 Console" entity's
MegaDrive component (Running). With the variable set, `ctest` also runs the NHL '94 boot, speed and
determinism tests.

## Exporting

File > Export Application (or the `export.app` command) writes `<Name>.app` with the runtime, the project
and prebuilt Mega Drive modules. On macOS the bundle is signed ad hoc.

## Development

Read [AGENTS.md](AGENTS.md) before changing the engine: layout, code style (Hazel conventions), testing
rules and the copyright boundary.
