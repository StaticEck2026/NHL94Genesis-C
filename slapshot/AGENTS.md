# Slapshot: development guidelines

Standing rules for anyone (a person or an AI agent) changing the Slapshot engine. The repository root's
`AGENTS.md` covers the game port this engine lives beside; this file covers everything under `slapshot/`.

Slapshot is a 2D game engine for macOS (Apple Silicon) that can also assemble, load and run Sega Mega
Drive / Genesis code. It is production software: no hacks, no "temporary" shortcuts, no untested code paths.

## Layout

| Path | What |
|---|---|
| `Slapshot/src/Slapshot/` | The engine static library. One folder per subsystem (`Core`, `Scene`, `Renderer`, `Physics`, `Scripting`, `Audio`, `MegaDrive`, `Agent`, `Project`). |
| `Slapshot/src/Platform/` | Platform back ends: `Metal`, `macOS`, `Headless`. Nothing outside this folder includes a platform header. |
| `Slapshot-Editor/` | The editor executable. |
| `Slapshot-Runtime/` | The runtime executable that exported games ship with. |
| `Slapshot-Tests/` | Unit and integration tests (doctest). Mirrors the engine's folder structure. |
| `Programs/NHL94/` | NHL '94 as a hosted program: the repository's `src/` game code on Slapshot's hardware (`NHL94Program.c`). |
| `Projects/FeatureTest/` | The feature test project: every component, the whole Lua API, assembly/C/hosted Mega Drive modules. Its Lua runner (`Scripts/FeatureTest.lua`) checks everything in play mode; `FeatureTestProjectTests.cpp` runs it. Add a check there for every new feature. |
| `Slapshot/Resources/` | Engine resources shipped with exported games (the Mega Drive C runtime). |
| `tools/` | Development scripts: test-vector generators, differential drivers, the agent client (`slapshot_agent.py`), asset generators. |

## Build and test

```bash
cmake -S slapshot -B slapshot/build -G Ninja -DCMAKE_BUILD_TYPE=Debug
```

```bash
cmake --build slapshot/build
```

```bash
ctest --test-dir slapshot/build --output-on-failure
```

* Warnings are errors (`-Wall -Wextra -Wpedantic -Werror`) for engine code.
* On Linux only the headless platform is built (software renderer, null audio device, no window). Use it
  for CI and for agent-driven work. The Metal, Cocoa and GameController code builds on macOS only.
* Every change must leave `ctest` green. A change that cannot be covered by a test needs a sentence in the
  commit message saying why.
* Run one suite or case: `build/Slapshot-Tests/Slapshot-Tests -tc="*pattern*"`. Engine logs are hidden in
  tests; `SLAPSHOT_TEST_LOG=1` shows them.
* Sanitizers: configure a second tree with `-DSLAPSHOT_SANITIZE=ON` and run the tests there before
  committing changes to the hardware cores, the assemblers or anything that parses external data.
* The macOS layer (`Platform/macOS`, `Platform/Metal`, `MetalImGuiBackend.mm`) only builds on macOS. Keep
  its public headers plain C++; Objective-C++ types stay in `.mm` files and `MetalDevice.h`/`MetalObjects.h`.

## Code style (Hazel conventions)

The style follows [Hazel](https://github.com/TheCherno/Hazel). When this file is silent, do what Hazel does.

* **C++20.** Standard library first; a new third-party dependency needs a reason.
* **Indentation:** tabs. **Braces:** Allman (opening brace on its own line) for types, functions and
  control flow; a namespace's brace stays on its line (`namespace Slapshot {`). Contents of a namespace
  are indented one tab.
* **Names:**
  * Types, functions, methods, namespaces, enum values, files and folders: `PascalCase`
    (`SpriteRendererComponent`, `OnUpdate`, `Renderer2D.cpp`).
  * Member variables: `m_PascalCase`. Static variables: `s_PascalCase`. Public data members of plain
    structs: `PascalCase` with no prefix.
  * Local variables and parameters: `camelCase`.
  * Macros: `SS_UPPER_CASE`. Constants: `constexpr` with `PascalCase` or `c_PascalCase` at file scope.
* **Everything is in `namespace Slapshot`.** Mega Drive hardware lives in `Slapshot::MegaDrive`.
* **Headers:** `#pragma once`. Include order: the file's own header, engine headers
  (`"Slapshot/Core/Base.h"`, full path from `src`), third-party, then standard library. Every header
  compiles on its own.
* **Ownership:** `Ref<T>` (shared) and `Scope<T>` (unique) from `Core/Base.h`; create with `CreateRef` /
  `CreateScope`. No naked `new` / `delete`. Raw pointers are non-owning.
* **Errors:** `SS_CORE_ASSERT` / `SS_ASSERT` are for programmer errors and compile out of Release builds.
  Bad external data (files, ROMs, scripts, assembly source, agent commands) is never an assert: return a
  result the caller can report (`bool` + message, `std::optional`, or a `Result` struct). The engine does
  not use exceptions for control flow; third-party exceptions are caught at the boundary.
* **Logging:** `SS_CORE_*` macros in the engine, `SS_*` in clients (editor, runtime, games). `std::format`
  syntax.
* **Integers:** fixed-width types (`uint8_t`, `uint32_t`, …) for hardware state, file formats and
  serialized data.
* **Comments** explain why, or document behaviour a reader cannot see from the code (hardware quirks,
  timing, file-format details). No commented-out code.
* `enum class` always. `override` always. `const` wherever true. `[[nodiscard]]` on results that must not
  be ignored.
* One class per file pair, named after the class. Platform-specific implementations are named
  `<Platform><Class>` (`MetalTexture`, `HeadlessWindow`).

## Tests

* Framework: doctest. One `<Subject>Tests.cpp` per subject under `Slapshot-Tests/src/<Subsystem>/`.
* Test names are sentences that state the behaviour (`"ADD.w sets carry and overflow"`), not function names.
* Tests are deterministic: no wall-clock time, no network, no dependence on test order, fixed RNG seeds.
* Hardware cores are tested three ways: hand-written cases for documented behaviour, differential vectors
  generated by an independent implementation (see `tools/`), and small programs run end to end.
* Tests never need a copyrighted ROM. Tests that can use one read its path from an environment variable
  (`SLAPSHOT_NHL94_ROM`) and are skipped, visibly, when it is not set.

## Mega Drive rules

* Hardware components (`M68000`, `Z80`, `Vdp`, `Ym2612`, `Psg`) are self-contained: they depend on
  `Core/Base.h` and the standard library only, talk to the rest of the machine through a small bus
  interface, and hold all their state in members so several machines can run at once and state can be
  saved and restored.
* Emulate documented hardware behaviour. When accuracy is traded for simplicity, say so in a comment at
  the place it happens.
* Timing is in master clocks (NTSC 53,693,175 Hz; PAL 53,203,424 Hz). The 68000 runs at master/7, the Z80
  at master/15, the YM2612 produces a sample every 144 of its clocks (master/7/144, 53,267 Hz NTSC), the PSG
  one every 16 of its clocks (master/15/16).

## Assets and copyright

Never commit a commercial ROM or anything extracted or generated from one (graphics, sound, save states,
screenshots, frame hashes of copyrighted pictures). ROMs and retail assets are supplied by the user at
run time or build time through a path in project settings, a command-line option or an environment
variable. Test fixtures are written by hand or generated by code in this repository.

## Lua bindings

* Lua is compiled as C++, so `lua_error` and the `luaL_check*` functions unwind with an exception and
  the bindings' destructors run. Never wrap a call into Lua in `catch (...)`: it would swallow the error.
  Don't mark a function `noexcept` if a Lua error can pass through it.

## The editor and the agent protocol

* Editor operations live in `EditorContext`; the ImGui panels and `AgentProtocol` are thin layers over it.
  A new editor feature gets a context method, a protocol command (with a `help` description) and a panel
  control, and its test drives the protocol.
* Protocol handlers return `CommandResult` and read parameters through `Params`; they never throw and never
  crash on bad input. Paths from commands go through `AssetManager::ResolvePath` (no escaping the assets).

## Before committing

1. Build with no warnings and run the full test suite.
2. Review your own diff against this file: style, error handling, tests, no leftovers.
3. Commit messages: imperative subject line, then what changed and why.
