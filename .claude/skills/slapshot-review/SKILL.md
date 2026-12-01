---
name: slapshot-review
description: The review to do before committing a change to Slapshot - style, error handling, tests, the copyright boundary and the macOS layer. Use before every commit under slapshot/.
---

# Reviewing a Slapshot change

Go through the diff (`git diff` and new files) against `slapshot/AGENTS.md`:

1. **Builds clean**: no warnings (`-Werror`), and the full suite passes (`slapshot-build-and-test`). Run the
   sanitizer build for changes to hardware cores, assemblers or parsers of external data.
2. **Style**: Hazel conventions - tabs, Allman braces (namespace braces on the same line), `PascalCase`
   types/methods, `m_`/`s_` members, `Ref`/`Scope`, `#pragma once`, include order, `SS_CORE_*` logging.
3. **Errors**: external data (files, ROMs, scripts, modules, protocol requests) never asserts or throws;
   it returns an error with a useful message. No crash on hostile input: lengths and indices are checked,
   paths stay inside the asset directory.
4. **Tests**: every behaviour change has a test that would fail without it. New features get a check in
   `Projects/FeatureTest/Assets/Scripts/FeatureTest.lua` when they are reachable from Lua or components,
   and a protocol test when they are editor operations.
5. **Determinism**: tests use no wall-clock time, network or randomness without a fixed seed.
6. **Copyright**: no ROM, extracted asset, ROM-derived hash or screenshot of copyrighted content is added.
7. **macOS layer**: public headers stay plain C++; if you cannot build on macOS, say so in the commit
   message.
8. **Docs**: README, AGENTS.md, skills and `help` descriptions match the change.

Fix what you find, re-run the tests, then commit with an imperative subject and a body explaining why.
