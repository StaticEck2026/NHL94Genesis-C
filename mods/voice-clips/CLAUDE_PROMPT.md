# Brief for Claude Code: play the new voice clips in the NHL 94 C port

You are working in `NHL94Genesis-C-Port` (abdulahmad's C port of NHL '94 Genesis, built on the labelled NHL94Genesis
disassembly; the game code is 1nput's `ninety-four`). Abdul (the owner) asked for the voice clips in `mods/voice-clips/` to be
played by the port. This file is the whole brief. Read it, then the repo's own rules, then do the work in small units.

## 0. Read first, and the rules that bind you

1. `AGENTS.md` (gates, lanes, units, credit, netplay security), `CONTRIBUTING.md`, `docs/VANILLA.md`, `docs/RULES.md`,
   `docs/C_PORTS_HANDOFF.md`, `docs/ROSTERS.md`, and the README sections on the rink announcer, the Sega CD "Ron Barr
   scouting voice" and "Rink announcer: when he speaks".
2. This is a **new host feature** (a sound extra). In AGENTS.md's lanes that is "Needs Abdul first": Abdul asked for it
   (message t1552u: "Put it in the mods folder in the 94 c port and give me a prompt for Claude to implement it"), so build it, but
   keep it small, opt-in and off by default, and list every decision you made that he may want to change in the PR body.
3. **The retail game must not change.** With the option off (the default), and in `make VANILLA=1`, the game, its frame hashes,
   its saved states, its replays and its netplay are exactly as before. The voice is sound only: it never writes game state,
   never draws a different frame, never changes a wait or a RNG draw, and is not part of a saved state or a rule.
4. The retail game's audio is never shipped or committed. The player's own `XBRUCE2.VIV`, `XRBARR2.VIV` and Sega CD disc stay
   where the port already finds them (beside the program). The clips in `mods/voice-clips/` are our own original voices and are
   the only audio this feature adds. Never commit a ROM, a state, a capture, or anything made from the games' audio.
5. Gates (AGENTS.md): `make` (warnings are errors), `make test && make lockstep && make golden-check`,
   `python3 tools/check_names.py --check`, `tools/check_vanilla.sh`, `make VANILLA=1 nhl94`, and `sh native/overbar/tests/netsec.sh .`
   must print `netsec ok` if you touch anything that reads a file or the network. A change passes only when those programs say so.
6. Credit: keep the derivative-work credit near the top of the README, and put it in any text file you add that could ship in a
   release archive (the README in `mods/voice-clips/` already has it).
7. Branch off the current `main`, one short branch per topic, normal merge commit, no force-push, **do not merge**: open the PR and
   leave it for Abdul. Commit after each finished unit. Other games' names never go in code comments (AGENTS/CONTRIBUTING).
8. On the user's laptop only git and file copies are allowed in `C:\Repository`: no builds, DOSBox, make or tests there. Build and
   test on the box or in CI.

## 1. What is in `mods/voice-clips/`

* `clips.csv`: 1,699 rows. Columns: `clip, role, kind, set, team, slot, number, player, text said, length in seconds, game file, master file`.
* `rink-announcer/game/*.flac` (45), `highlights-host/game/*.flac` (75): 11025 Hz, 16-bit, mono. **The files are lossless FLAC now (they were WAV): see `CLAUDE_FLAC_PROMPT.md` for how the loader reads them; where this brief says "WAV" for a clip file, read "the decoded PCM of the file" (the same samples).** `scouting-host/game/*.flac` (1,539): 16276 Hz,
  16-bit, mono. Level matched to the retail clips of each voice and band limited like them (they are not packed: unpack nothing).
  `rink-announcer/master`, `highlights-host/master`: 44100 Hz masters, for tests and listening only; the port plays the `game` files.
* Rows with slot `X` (modern players beyond a matchup's six) have no number; two rows may share one `game file`. Find a scouting player by his name.
* A file name is the clip name with `/` turned into `_` and `.PCM` dropped (`OPE/ANALW.PCM` is `OPE_ANALW.flac`, `SEA.TEA` is
  `SEA_TEA.flac`). Always look a clip up in `clips.csv`; never build a path by hand.
* `clips.csv` is the index. Parse it with a small, strict CSV reader (quoted fields, `""`, no embedded newlines in these rows) and
  check every length and the file's RIFF header yourself; the files are data, not code.

### The roles and what each clip says

| Role | `kind` | Said | Example |
| --- | --- | --- | --- |
| rink-announcer | `TEA` | the bare city or nation | `SEA.TEA` "Seattle." (opens "goal / penalty / penalty shot": "Seattle goal number ...") |
| rink-announcer | `FRM` | "from <place>," in the three stars | `SEA.FRM` "from Seattle," |
| rink-announcer | `PEN` | "for <penalty>" | `FIGHTING.PEN` "for fighting.", `INSTIGAT.PEN` "for instigating." |
| rink-announcer | `COR` | `4MIN.COR` "Four minutes." (a double minor) | |
| highlights-host | `RNK` | where the game is, mid sentence | `SEA.RNK` "Climate Pledge Arena in Seattle," |
| highlights-host | `AWA`, `HOM` | the away team (mid sentence), the home team (ends it, falling) | `SVK.AWA` "Team Slovakia,", `SVK.HOM` "Team Slovakia." |
| scouting-host | `welcome` | the home team's welcome | `NOW/SEA.PCM` "Welcome to a sold out Climate Pledge Arena, home of the Kraken." |
| scouting-host | `team` | a 5 to 7 line team write-up | `OPE/SEAT.PCM` |
| scouting-host | `player` | a 5 to 7 line player write-up (about 15 to 19 s) | `CUR/EDMLW.PCM` |

Scouting clip names by set (the `set` column says which): modern sets `NOW/<TEAM>` (welcome, the same in all three),
`OPE|DEA|CUR/<TEAM>T` (team) and `OPE|DEA|CUR/<TEAM><slot>` (starters; slots `C LW RW LD RD G`); 1993-94 Opening Night
`1993-94/<TEAM><slot>`, 1993-94 Trade Deadline `1993-94/<TEAM><slot>_TD`; 2026 Olympics `OLY/<CC>` (welcome), `OLY/<CC>T`
(team), `OLY/<CC><jersey number>` (a player: look him up by the `number` column). Teams use the roster set's own abbreviations
(`LAK NJD TBL SJS VGK UTA` and so on for the modern sets, the cartridge's `ANH LA NJ SJ TB OTW` for 1993-94, the Olympic
nation codes `CAN CZE DEN FIN FRA GER ITA LAT SUI SVK SWE USA`).

### What is NOT in the folder, and must come from the player's own files

* Numbers, "goal number", "assisted by", "penalty on", "minutes", "first star", "one minute left", and every team the retail bank
  already has: NHL 95 PC's `XBRUCE2.VIV` (the port already reads it: `native/announcer.c`).
* Ron Barr's fixed 95 PC phrases for the highlight sentence ("take you now to", "highlight", "of", "game between", "and"):
  `XRBARR2.VIV` (47 FB speech clips; `announcer.c` can already unpack them (`speech_clip`) but does not play them yet).
* The Sega CD's fixed scouting paragraphs ("Hi, I'm Ron Barr for EA Sports", "Let's take a look at tonight's matchups", "Hit the
  start button ...") and, for the cartridge's own teams, its write-ups: the player's Sega CD disc (`native/segacd.c`).
* So a new clip **adds to** a retail sentence; it is never a whole sentence on its own. The new voices are a different voice
  from the retail one, and that is accepted: they were made in the same style (pace, room, level) so that a new clip sits between
  retail ones.

## 2. What the port already does (verify every claim below in the code before you rely on it)

* `native/announcer.c` / `announcer.h`: the rink announcer. Clips are kept sorted by upper-case name in `A.clips` (`struct clip
  { name[16]; int16_t *pcm; long len; int speech; }`), played at `RATE 11025` with `GAIN 0.9f` on two alternating channels, queued
  in `A.queue` (`QUEUE 48`), mixed by `announcer_mix(out, frames, rate)` (called from `native/frontend.c` and headless from
  `native/main.c`). Its sentences follow NHL 95 PC's `SayGoal`, `SayPenalty`, `SayPenaltyShot`, `SayOneMinuteLeft`, three stars.
  Clips are found by name ("BOS.tea", "goalnum.cor", "7.num"). It exposes `announcer_speaking()` (the Sega CD song ducks under
  it) and waits for Ron Barr (`segacd_voice_busy()`). `RULE_ANNOUNCE` ("when he speaks") makes play wait for the speech.
  `--announcer FILE`, `--announcer-find`, `ANNOUNCER_LOG` exist for headless tests.
* `native/segacd.c`: the Sega CD disc's scouting voice. `src/scout.c` + `src/setup.c` (about lines 770 to 830) run the
  MATCHUPS screen: `g.TestList` is the paragraph list (hello, welcome, the teams' form, hot/cold players, crowd record, start),
  the text player types each paragraph, `cd_event_hook(CD_EV_PARAGRAPH, n)` fires per paragraph, `cd_scout_hook(CD_SCOUT_FRAMES + n)`
  returns the voice's length in game frames (the game waits that long: `scout_voice_left`), `cd_scout_text(n)` returns the paragraph's
  text, `scout_disc` says the report is the disc's. Paragraph `0x1A` is the welcome (the disc has one per team, `0xEA + art`).
  Both hooks are declared in `src/game.h` and are `NULL` in the cartridge's game. Never on in a session (netplay): every machine
  would need the disc; keep that rule for the new text and voice too.
* `mods/ticker.c`, `src/scoreboard.c` (`DoHiLights`, `SetScore`, `gsfhl`): the score ticker's highlights of the other games in the
  round (`RULE_TICKER_HL` lets them start from the pregame). This is where NHL 95 PC says "take you now to <rink> highlight of
  game between <away> and <home>" (`SayHighlightIntro`, `ShutdownSpeech.c` in NHL 95 PC). Confirm in `src/scoreboard.c` what
  moment of the cartridge's game matches it and which team numbers are known there.
* Roster sets: `src/rosters.h`, `native/rosters.c`, `native/rosters9394.inc`, `mods/rosters-modern/`. Find out how a roster set is
  chosen today (read docs/ROSTERS.md and docs/ROSTERS-1993-94.md for the current rosters row and flags) and what
  identifies the active set and each team's abbreviation at run time. A game's teams carry `abbr` in `struct RosterTeam`.
* Host options: `native/frontend.c` (`cd_opts[...]`, for example `CD_ANNOUNCER` `pc_announcer` "Rink announcer"), `native/menuopts.c`,
  `native/optionsui.c`, settings in `settings.ini` as `game.<key>`, and `native/vanilla/stubs.c` for the vanilla build.
* `tools/scouttest.py` is the model for a test of the scouting voice with a made-up disc; `tools/pcsfx_check.py`, `tools/pccrowd_check.py`
  are models for sound checks. `docs/VANILLA.md` lists which folders are in `make VANILLA=1`.

## 3. Design (keep to it unless the code shows it cannot work; then say why in the PR)

### 3.1 One new host module: `native/voiceclips.c` and `native/voiceclips.h`

* `voiceclips_start(void)` finds the folder (a thread, like `announcer_start`): `voice-clips/` beside the program, or up to three folders
  below it as the other files are found, or `mods/voice-clips/` when run from a checkout; `$NHL94_VOICE_CLIPS` and the headless
  `--voice-clips DIR` override. It reads `clips.csv`, checks the header, keeps only rows whose `game file` exists and has a valid
  header (RIFF/WAVE, PCM, 1 channel, 16 bit, the rate that role expects), and builds hash tables:
  `(role, clip)` and, for scouting players, `(set, team, slot)` and `(set, team, number)`.
* Clips are read lazily on first use (the Sega CD set is about 805 MB of PCM (514 MB as FLAC): never load it all), through a small LRU of decoded `int16_t`
  buffers capped at a few MB; a rink or highlights clip is tiny and may stay. A clip is read on a worker thread and the game thread
  never waits on a file: if a clip is not ready when asked for, treat it as missing for that moment (section 3.5). Validate every
  length before use (`len > size - at`, never `at + len > size`); the clips are hostile data like any file; cap a clip at 40 s.
* API (suggested): `voiceclips_found()`, `voiceclips_set(int on)`, `const struct vclip *voiceclips_find(role, const char *clip)`,
  `const struct vclip *voiceclips_scout(set, team, slot_or_number, kind)`, `int voiceclips_mix(int16_t *out, int frames, unsigned rate)`.
  Resample at play time to the output rate (the existing code's resampler if there is one, else linear interpolation from the clip's own
  rate; never assume the output is 44100 or 48000). No clip is ever resampled twice.
* `native/vanilla/stubs.c` gets no-op stubs, and nothing in `src/` includes the new header (`tools/check_vanilla.sh` must pass).

### 3.2 The toggle

* A Game page row **"New voice clips"** (a rule-style Game row kept like the other Game rows: see `native/frontend.c` near line 743 for where each is saved; `off` / `on`), **off by default** (the cartridge's and
  every preset's default; Abdul decides about "Recommended" later, say so in the PR). Add the row's help text in the same style as
  the others (`game_help[...]`), a README row next to "Rink announcer", and the row says "(no voice clips found)" like the
  announcer's row does when the folder is missing. Each role needs its own on/off only if it is cheap; otherwise one row, with the
  three roles following their existing rows (rink announcer on, Ron Barr voice on, a new "Highlights host" row off) and the new
  clips used only where those rows are on. Decide, document, and keep the row names short.
* Headless: `--voice-clips DIR` (use that folder and turn the feature on), `--voice-log` / `VOICE_LOG=1` (one line per clip said: frame,
  role, clip, file, or `MISSING <what>`), and the existing `--wav` capture mixes it in as it mixes the announcer.

### 3.3 Where each role triggers

**A. Rink announcer** (extends `native/announcer.c`; do not duplicate its queue or its timing).
* Where `announcer.c` asks for a team clip by name (`<TEAM>.tea` in goal, penalty and penalty shot, `<TEAM>.frm` in the three stars,
  `.pen`, `.cor`), ask `voiceclips_find("rink-announcer", name)` first for the roster set's team abbreviation and use that clip in
  its place, else the retail clip, else behave exactly as today (nothing said for a team the bank lacks). Map retail abbreviations to
  the roster set's (95 PC's `ANA`, `LA`, `NJ`, `TB`, `SJ` against the modern `LAK`, `NJD`, `TBL`, `SJS`): `native/rosters.c` knows
  both; take the mapping from there, never a second table.
* Penalty types: the cartridge's fight and "instigator" penalties have no retail clip today (`announcer.c` says nothing for them); say
  `FIGHTING.PEN` and `INSTIGAT.PEN` there, and `4MIN.COR` for a double minor, but only where the rules in force already announce
  that penalty (do not add a penalty the rules do not call).
* Keep the timing: the new clips are no longer than the longest retail clip of their kind (checked), so `RULE_ANNOUNCE` waits, the
  0.26 s overlap of the next clip, the two channels, the Sega CD duck and "waits for Ron Barr" all work unchanged. Do not
  change `GAIN` or the speech's level: the clips are already level matched.
* The announcer row's existing behaviour with the option off must be byte for byte today's.

**B. Highlights host** (new; uses the retail host's fixed phrases).
* Trigger: the moment the cartridge starts a ticker highlight of another game (`DoHiLights` / `StartHL`, confirm in `src/scoreboard.c`),
  once per highlight, when the highlight's two teams are known. Reach it through a new, null-by-default hook declared in
  `src/game.h` (in the style of `cd_event_hook`), called from the game with the away and home team numbers and nothing else; the host
  turns them into roster-set abbreviations. The hook must change nothing when it is `NULL` (the vanilla build) or when it is set.
* Sentence: "take you now to <RNK> highlights of game between <AWA> and <HOM>" = retail `takeynow`, `<TEAM>.RNK`, `highlite`, `of`,
  `gamebtwn`, `<TEAM>.AWA`, `and`, `<TEAM>.HOM` (NHL 95 PC's `SayHighlightIntro`; read the clip names in the `XRBARR2.VIV` the port
  already opens). For each of RNK, AWA and HOM use our clip if `highlights-host` has it for that team, else the retail clip, else
  **say no highlight sentence at all** (never a half sentence). If the retail fixed phrases are not there (no `XRBARR2.VIV`), the host
  stays silent. Queue it on the announcer's queue so two voices never overlap; the Sega CD song ducks as for the announcer.
* The highlight's picture and timing are the cartridge's; do not make the game wait for this sentence (it may be cut when the next
  event comes: add `voiceclips_stop`/`announcer_stop` to the places that already stop the voice: pause, leaving the game).

**C. Scouting intro for the MATCHUPS screen** (Sega CD style; the biggest piece; do it last, after A and B are merged-quality).
* Applies only when the game's roster set is **not** the cartridge's (a modern set, the 1993-94 sets, the Olympics) and the option
  is on: for the cartridge's own teams the disc's own voice and text stay (`segacd.c`), unchanged.
* The report keeps the disc's structure, so the fixed paragraphs (hello, "Let's take a look at tonight's matchups", "Hit the start
  button") play from the disc when it is there. For each variable paragraph, use our text and clip instead of the disc's:
  the home team's welcome (paragraph `0x1A`), each team's write-up, and the matchup starters in the matchup order the screen uses
  (the centre, the left wing, the right wing, the left defence, the right defence, the goalie for each side; confirm the order and
  the roster slots in `src/scout.c` and `src/setup.c`, the comments there give `pos[]`). Our clip's `text said` is the paragraph's
  text, already wrapped for 5 to 7 lines of at most 60 characters, so it types as the disc's text does.
* Look-up, from the active roster set and team to a clip, through `clips.csv` (columns `set team slot number kind`), never by string
  surgery: the set's name maps to the `set` column (`2025-26 Opening Night`, `2025-26 Trade Deadline`, `Current`, `1993-94 Opening
  Night`, `1993-94 Trade Deadline`, `2026 Olympics`); a modern or 1993-94 starter by `(set, team, slot)`, an Olympic one by
  `(set, team, number)`; a welcome by `(set or "modern sets", team, kind welcome)`. Decide how the host learns which set is active
  and say so; if the code cannot tell, add the smallest honest way (the roster set's folder name) and flag it.
* Text on screen: the text player's font has a limited character set. The paragraphs are plain ASCII except a few foreign
  letters in club names and `'`, so make a display-only folding (`ö`->`o`, `ü`->`u`, `å`->`a`, `š`->`s`, `ā`->`a`, and so on) that never
  touches the audio, and test every paragraph in `clips.csv` through the font's table (`src/scout_strings_gen.h`, `tools/gen_strings.py`)
  so none prints a blank or garbage. The text player treats some characters as controls (find them in `src/scout.c` and the disc text's decoder in
  `native/segacd.c`): none may appear in our text; check every row, and reject or escape one that would trigger a control.
* Timing: `cd_scout_hook(CD_SCOUT_FRAMES + n)` must return our clip's length in game frames, as the disc's does, so the game's own count
  waits for the voice. `scout_voice_left` already adds them. Only use our clip when its file is ready (section 3.5); the other
  paragraph then runs as the cartridge would without voice.
* Never in a session (netplay or a rollback game), same as the disc's report. Our voice and text are host-only, so a machine with
  the clips and one without would not stay in step: keep the existing rule and a clear row text for it.
* Our text says "last season" for the season before the set (1992-93 for the 1993-94 sets, 2024-25 for 2025-26 Opening Night,
  Trade Deadline and the Olympics, 2025-26 for Current). Do not rewrite it; if the game's date makes it wrong, tell Abdul.

### 3.4 Mixing

Add the new voice to the same mix path as `announcer_mix` (`native/frontend.c` and `native/main.c`'s headless `--wav`), after the
Sega CD music and effects, at unity gain times the voice's own existing gain; clip with saturation, never wrap; mono to both sides as
the announcer does. The Sega CD song ducks under any new voice through `announcer_speaking()` (or a sibling flag next to it). Add a
peak/RMS guard in the test (section 5), not in the game.

### 3.5 Fallbacks (all of them silent and non-fatal)

* Folder not found, `clips.csv` bad, a file missing, bad header or too long: that clip (or the whole feature) is skipped with one
  `VOICE_LOG` line; the game behaves exactly as with the option off. One warning on stderr per run, never one per frame.
* A role's retail files missing (`XBRUCE2.VIV`, `XRBARR2.VIV`, the disc): that role does not speak (a new clip is never a whole sentence).
* A team or player with no clip in `clips.csv` (a few players have no clip: `EA-NHL-Tools/Voice-Clips/missing/` and the rows of `clips.csv` say which, and the Olympic
  coaches have none): the retail clip, else nothing, per role as above.
* The row shows "(no voice clips found)" and cannot be turned on while nothing was found.

## 4. Order of work (one PR per unit, or one PR with these as separate commits; each passes all gates)

1. `native/voiceclips.{c,h}`: loader, index, lazy clips, API, vanilla stubs, settings row, `--voice-clips`, `--voice-log`, README rows.
   No sound yet. Test: `tools/voicetest.py` (below), including hostile CSV and WAV cases.
2. Mixer and the rink announcer (A). `ANNOUNCER_LOG`-style check that an Anaheim, Seattle, a 1993-94 and an Olympic goal and
   three-stars each pick the new clip and that a retail-only team still picks the retail clip.
3. Highlights host (B): the hook in `src/game.h`/`src/scoreboard.c` (no behaviour change, every frame hash identical), then the host.
4. Scouting (C).
5. Docs: README section ("New voice clips"), `docs/VANILLA.md` (host layer row), `mods/voice-clips/README.md` if the file layout changes.

## 5. Verification (a change that does not pass these does not go in)

* `make`, `make test`, `make lockstep`, `make golden-check`, `python3 tools/check_names.py --check`, `tools/check_vanilla.sh`,
  `make VANILLA=1 nhl94`, `sh native/overbar/tests/netsec.sh .`, and the repo's existing sound and scouting tests (`tools/scouttest.py`,
  `tools/pcsfx_check.py`, `tools/pccrowd_check.py`) all as green as they were before your change. **Every frame hash is identical with
  the option off and with it on** (the voice never touches game state): run `make golden-check` with the row on as well (a headless flag).
* `tools/voicetest.py` (new, in the style of `tools/scouttest.py`; no retail files, no ROM-derived audio): build a made-up folder in
  `out/` with a `clips.csv` and tiny generated WAVs (a sine of a known length in each role's rate), plus a made-up `XBRUCE2.VIV`-style bank
  as the existing tests make theirs, then check: (a) the loader accepts good rows and rejects bad ones (wrong rate, stereo, 8 bit,
  truncated, oversize, a path with `..`, a missing file, a CSV with a quote or a very long line) without crashing, also under `make golden-ubsan`; (b) a goal for a team that has a clip says the new clip, a team without one says the retail clip, no team
  says nothing; (c) the highlight sentence uses the right retail phrases around our team clips and says nothing when a phrase is
  missing; (d) the scouting paragraph's frame count equals the clip's length in frames and its text is the row's text; (e) the headless
  `--wav` capture is not silent, never clips (peak below full scale), and the Sega CD song is ducked while a new clip plays; (f) with the
  option off the capture is identical to a capture made by the unchanged build (compare hashes of the PCM).
* The real clips: run a headless game with `--voice-clips mods/voice-clips` and the log on, and check against `clips.csv`: every
  `kind` of every role was said at least once for some team; no `MISSING` for a team that has a row; lengths in the log equal `length in
  seconds`; and print the table of paragraph texts that fail the font check (it must be empty).
* Listen: render a goal, a penalty, the three stars, a highlight sentence and one scouting paragraph per set to a WAV with `--wav`,
  and read each back with any speech recogniser you have (install one on the box if none is there) to confirm the words come out in order.
  Say what you could not listen to; do not claim a sound is good without having heard it or read it back.
* Report in the PR: the gates' output, what each role does now, the decisions you made (default row state, retail fallbacks, how the
  roster set is identified, text folding), anything that did not work, and what Abdul has to decide. Do not merge. Do not touch `main`.

## 6. Do not

* Do not load the whole folder at start, do not copy clips into a state, a replay, a rule or the netplay stream, and do not make the
  game wait on a file or a decoder.
* Do not change `src/` beyond null-by-default hook declarations and calls with no effect, and do not touch the vanilla path.
* Do not add retail audio, a ROM, or generated audio of any other voice; do not re-encode or edit the clips (ask Abdul to re-make them).
* Do not claim the voices are anyone's: they are original ("Walt Kerrigan", "Dale Whitmore", "Grant Ellery").
