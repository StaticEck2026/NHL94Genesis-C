---
name: slapshot-build-and-test
description: Configure, build and test the Slapshot engine (slapshot/), run single test cases, sanitizer builds, and regenerate test vectors. Use before and after any change under slapshot/.
---

# Building and testing Slapshot

All commands run from the repository root. Read `slapshot/AGENTS.md` first.

## Build

```bash
cmake -S slapshot -B slapshot/build -G Ninja -DCMAKE_BUILD_TYPE=Debug
```

```bash
cmake --build slapshot/build
```

Warnings are errors. On Linux the headless platform is built; the macOS layer (Metal, GLFW) builds only on
macOS.

## Test

```bash
ctest --test-dir slapshot/build --output-on-failure
```

One case or a group (doctest patterns):

```bash
slapshot/build/Slapshot-Tests/Slapshot-Tests -tc="*Tilemap*"
```

Engine logs are hidden in tests; `SLAPSHOT_TEST_LOG=1` shows them. Tests that need the NHL '94 ROM read
`SLAPSHOT_NHL94_ROM` and report themselves skipped without it. The C module tests need an m68k GCC
(`m68k-elf-gcc` or `m68k-linux-gnu-gcc`, or `SLAPSHOT_M68K_PREFIX`).

## Sanitizers

```bash
cmake -S slapshot -B slapshot/build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DSLAPSHOT_SANITIZE=ON
```

```bash
cmake --build slapshot/build-asan && slapshot/build-asan/Slapshot-Tests/Slapshot-Tests
```

Required before committing changes to the CPU cores, the VDP, the sound chips, the assemblers, or anything
that parses external data (scenes, modules, protocol requests).

## Test vectors

The CPU and assembler tests replay committed vectors from `slapshot/Slapshot-Tests/data`. Regenerate them
only when an oracle-independent reason requires it, with the deterministic generators:

* `tools/GenerateM68000Vectors.py` (needs Python `unicorn`)
* `tools/GenerateZ80Vectors.py` (needs Python `z80`)
* `tools/AssemblerDifferential.py --work <scratch> --write-data` (needs GNU binutils for m68k and `z80asm`)

Each documents the cases where it deliberately differs from its oracle. Never edit vector files by hand.

## Feature test

`slapshot/Projects/FeatureTest` checks every component and the whole Lua API from inside the running game
(`Scripts/FeatureTest.lua`). When you add an engine feature, add a check to that script; the test fails on
any failed check.
