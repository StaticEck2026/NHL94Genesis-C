---
name: slapshot-megadrive-modules
description: Write, build, run and debug Mega Drive modules in Slapshot - 68000/Z80 assembly, C for the 68000, ROM images and hosted C programs such as NHL '94 - and share state between them and Lua. Use when working with .ssmd files, MegaDrive components or the Mega Drive debugger.
---

# Mega Drive modules

A `MegaDrive` component runs a module and shows its picture on a quad (the entity's scale is its size).
The module is a `.ssmd` file, or a bare `.asm`/`.s` (assembly), `.c` (C) or `.bin`/`.md`/`.gen` (ROM).

## .ssmd

```json
{
	"Module": "Title",
	"Type": "Assembly",
	"Sources": ["main.asm"],
	"Z80Sources": ["sound.z80"],
	"IncludeDirectories": ["include"],
	"Defines": { "DEBUG": 1 },
	"Region": "NTSC",
	"Controllers": ["SixButton", "ThreeButton"],
	"SaveRam": "title/save.srm",
	"Shared": {
		"score": { "Symbol": "Score", "Type": "U16" },
		"lives": { "Address": "$FF0010", "Type": "U8" }
	}
}
```

Types: `Assembly`, `C`, `Rom` (with `"Rom": "file"` or `{"Environment": "VAR", "Path": "file"}`),
`Hosted` (with `"Program": "nhl94"`). Controllers: `ThreeButton`, `SixButton`, `None`, or `EA4WayPlay`
alone. Save RAM files live in the user data directory, never in the project.

## Assembly

Slapshot's own assembler: Motorola syntax with asm68k/SNASM68K and vasm directives (`equ`, `rs`, `dc`,
`dcb`, `ds`, `even`, `cnop`, `include`, `incbin`, `macro`, `rept`, `while`, `if`/`ifd`/`ifc`, `obj`/`objend`,
`opt`). The image must start at `$000000` (vector table, then the header at `$100`). Z80 sources are built
first to `<name>.bin` in the build directory, ready for `incbin`. `Slapshot-Tests/data/MegaDrive/TestRom.asm`
is a complete example: interrupts, a raster split, pads, a Z80 driver and FM sound.

## C

Needs an m68k GCC (`m68k-elf-gcc`, `m68k-linux-gnu-gcc`, or `SLAPSHOT_M68K_PREFIX`). Include
`slapshot_md.h` (VDP, pads, PSG/YM, `md_wait_vblank`, interrupt callbacks). Global variables are
available by name for `Shared` and `GetSymbol`. A program clears its variables at start-up: write shared
values once it has run a few frames. The runtime supplies 68000 multiply/divide helpers; `LinkLibgcc` is
only for toolchains whose libgcc targets the plain 68000.

## Lua

```lua
local md = Scene.FindEntityByName("Console"):GetMegaDrive()
local score = md:Read("score")
md:Write("lives", 3)
md:WriteWord(0xFF0100, 0x1234)
md:SetButtons(1, MegaDrive.Button.Start | MegaDrive.Button.A)   -- with AcceptInput false
```

Also `IsRunning`, `GetError`, `Start`, `Reset`, `SetPaused`, `RunFrames`, `GetSymbol`, `ReadByte/Word/Long`,
`GetColor`, `GetRegister`, `GetDisplaySize`, `GetPC`, `GetSharedNames`. A component's `MirrorPalettePath`
copies the console's colour RAM into a palette asset each frame, so native sprites can use its colours.

## Debugging (agent protocol)

`md.build` (diagnostics without running), then in play mode: `md.state`, `md.symbols`, `md.disassemble`,
`md.memory`, `md.write`, `md.breakpoint {"address": "$0002D8"}`, `md.step {"frames": 1}` /
`{"instructions": 10}`, `md.pause`, `md.reset`, `md.buttons`, `md.vdp`, `md.sprites`,
`md.image {"what": "screen|planeA|planeB|window|tiles|palette"}`, `md.savestate`. Hosted programs have no
68000 registers; their work RAM, VDP and shared values are available.

## NHL '94

The hosted program `nhl94` is the C port in this repository (`src/`) on Slapshot's hardware
(`slapshot/Programs/NHL94/NHL94Program.c`). It needs the user's own 1 MB US/Europe ROM (SHA-1
`7b1489ab501258133bf03e5f0892b77d04312580`), passed through `SLAPSHOT_NHL94_ROM`. Never commit the ROM or
anything derived from it. Keep the NHL94Genesis credit (see the repository README) in anything built from it.
