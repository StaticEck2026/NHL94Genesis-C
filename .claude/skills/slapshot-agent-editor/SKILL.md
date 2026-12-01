---
name: slapshot-agent-editor
description: Drive the Slapshot editor as an AI agent - create projects, author art, scenes, Lua scripts and Mega Drive modules, play, take screenshots, debug and export - through its JSON command protocol. Use when asked to build or change a game in Slapshot (for example "make me a Tetris game").
---

# Driving the Slapshot editor

The editor exposes every operation as a JSON command. Start one editor in the background with a socket and
send commands with the client; the editor keeps its state between calls.

```bash
slapshot/build/bin/Slapshot-Editor --headless --agent-socket /tmp/slapshot.sock > /tmp/slapshot-editor.log 2>&1 &
```

```bash
export SLAPSHOT_AGENT_SOCKET=/tmp/slapshot.sock
```

```bash
python3 slapshot/tools/slapshot_agent.py help
```

One command: `slapshot_agent.py COMMAND 'PARAMS_JSON'`. Many: write one `{"command": ..., "params": ...}`
per line to a file and run `slapshot_agent.py --batch FILE`. Every reply is `{"ok": true, "result": ...}` or
`{"ok": false, "error": "..."}`; read the error and fix the request rather than retrying it unchanged.
`editor.quit` stops the editor. Without a window, use `--headless`; with `--agent` instead of a socket the
editor reads requests from standard input.

## Workflow for a new game

1. `project.new {"directory": "...", "name": "..."}` (creates `Assets/` and `Scenes/Main.sscene`).
2. Art: `asset.image` turns rows of palette-index characters into a PNG (pixel art from text);
   `asset.palette` writes palettes for palette-indexed sprites and tilemaps. `asset.write` writes any text
   file (Lua scripts, modules) or binary (`base64`).
3. Scene: `entity.create` with `components` (call `component.list` for every component and its default
   fields). `component.set` changes fields; invalid fields are rejected with the field's name.
4. Behaviour: Lua scripts (`Script` component) return a table with `OnCreate`, `OnUpdate(dt)`,
   `OnDestroy`, `OnCollisionBegin(other)`, `OnCollisionEnd(other)`. The API: `Scene.*`, `Input.*`,
   `Physics.*`, `Audio.*`, `Log.*`, entity methods (`GetPosition`, `SetComponent`, `ApplyLinearImpulse`,
   `SetTile`, `PlayAnimation`, `GetMegaDrive`, ...), `Shared` (a table shared by all scripts) and
   `require("Scripts.lib.Module")`. `Projects/FeatureTest/Assets/Scripts/FeatureTest.lua` uses all of it.
5. Save: `scene.save`, `project.save`.
6. Check: `runtime.play`, `input.key {"key": "Left", "pressed": true}`, `runtime.step {"frames": 60}`,
   `viewport.screenshot {"path": "shots/a.png"}` (then look at the PNG), `lua.execute` to read state,
   `script.errors`, `entity.pick`, `runtime.stop`. `editor.screenshot` captures the whole editor window.
7. Ship: `export.app {"output": "..."}`.

Grid games such as Tetris work well as a Tilemap (one layer for the board, `SetTile` from Lua) plus a
script holding the game state; sprites and physics suit action games.

## Mega Drive modules

Write sources with `asset.write`, check them with `md.build` (diagnostics with file:line), attach them with a
`MegaDrive` component and play. Debug with `md.state`, `md.symbols`, `md.memory`, `md.write`,
`md.disassemble`, `md.breakpoint`, `md.step`, `md.pause`, `md.vdp`, `md.sprites`, `md.image` and
`md.savestate`. See the `slapshot-megadrive-modules` skill.

## Rules

* Asset paths are relative to the project's asset directory and cannot leave it.
* Never write a commercial ROM or anything extracted from one into a project or the repository. Projects
  refer to the user's ROM through an environment variable (`"Rom": {"Environment": "..."}`).
