# Brief for Claude Code: read the FLAC voice clips in the NHL 94 C port (dr_flac)

**Run this with your strongest available model at high (maximum) reasoning effort.** The loader reads files that are untrusted
data, the change must leave the retail game bit-identical, and the checks below are easy to get subtly wrong: do not use a smaller or
faster model, and do not skip steps to save effort. (Abdul: start the session with the strongest model and the highest effort setting.)

You are working in `NHL94Genesis-C-Port` (abdulahmad's C port of NHL '94 Genesis; the game code is 1nput's `ninety-four`). The voice
clips in `mods/voice-clips/` used to be 16-bit mono WAV. They are now **lossless FLAC** (865.7 MB of WAV became 524.5 MB of FLAC).
The port's loader, `native/voiceclips.c` from PR #288 ("New voice clips", opt-in, off by default), reads WAV only, so against the
FLAC folder it refuses every row. Your job: teach the loader to read FLAC with `dr_flac`, decoding to **exactly** the PCM the WAV
path produced, keep WAV working as a fallback, and change nothing else. This file is the whole brief. Read it, then the repo's own
rules, then do the work in small units.

## 0. Read first, and the rules that bind you

1. `AGENTS.md` (gates, lanes, units, credit, netplay security), `CONTRIBUTING.md`, `docs/VANILLA.md`, `docs/RULES.md`, the README sections
   on the new voice clips, and `mods/voice-clips/README.md` and `mods/voice-clips/CLAUDE_PROMPT.md` (the original brief: its sections
   0, 3.1, 3.5 and 5 still apply to everything you touch). Also read `native/voiceclips.c` (`wav_check`, `wav_read`, `load`, `reader`) and
   `tools/voicetest.py` before designing anything.
2. **The retail game must not change.** With "New voice clips" off (the default), and in `make VANILLA=1`, the game, its frame hashes,
   its saved states, its replays and its netplay are exactly as before. With it on, the game is **frame for frame identical** to
   the same run with it off: the voice is sound only. Decoding happens on the finder / reader threads, never on the game thread, and
   never changes a wait, a RNG draw or a game-state byte. The wait of a scouting paragraph is the clip's length in frames; a FLAC
   clip's length (its sample count) is the same number the WAV gave, so every wait is unchanged.
3. This is a host-side change inside the already-requested voice feature (Abdul asked for it: "yes", 2026-11-29, in the thread that
   produced this brief). Keep it small. List in the PR body every decision he may want to change.
4. No ROMs, game audio or private text are ever committed. The only audio here is our own original voices in `mods/voice-clips/`.
5. Gates (AGENTS.md), all as green as before your change: `make` (warnings are errors), `make test && make lockstep && make golden-check`,
   `python3 tools/check_names.py --check`, `tools/check_vanilla.sh`, `make VANILLA=1 nhl94`, `make golden-ubsan` (if it exists, run the voice
   tests under it too), and `sh native/overbar/tests/netsec.sh .` must print `netsec ok` (you touch a file reader). A change passes
   only when those programs say so.
6. Credit: keep the derivative-work credit near the top of the README, and add dr_flac to the credits (section 3.1).
7. **Branches.** The loader is not on `main` yet; it is PR #288, branch `claude/project-thread-01y5iz` (targets `mod/voice-clips`). The
   FLAC files are in PR "mods/voice-clips: lossless FLAC" (branch `mod/voice-clips-flac`, stacked on `mod/voice-clips-modern-extras`,
   PR #290, on `mod/voice-clips`). Make your branch off #288's branch, merge `origin/mod/voice-clips-flac` into it (a normal merge) so
   the real FLAC folder is under test, and open your PR **against #288's branch** (stacked, small diff: only your commits). If #288
   and the FLAC PR are already merged when you start, branch off `main` instead. One short branch, commit after each finished unit,
   normal merge commits, no force-push, **do not merge**, leave the PR open as a draft for Abdul.
8. On the user's laptop only git and file copies are allowed in `C:\Repository`: no builds, DOSBox, make or tests there. Build and
   test on the box or in CI.

## 1. What changed in `mods/voice-clips/`

* Every file under `rink-announcer/`, `highlights-host/`, `scouting-host/` (the `game/` and `master/` folders) is `.flac`, not `.wav`.
  `clips.csv` (1,699 rows, same 12 columns) has `.flac` in `game file` and `master file`. 1,779 files: game files are 11025 Hz
  (rink 45, highlights 75) and 16276 Hz (scouting 1,539), masters are 44100 Hz (120). All mono, 16-bit. Longest game clip is 25.8 s,
  largest FLAC file 508 KB.
* `pcm_sha256.csv` (`file,rate,frames,pcm sha256,wav bytes,flac bytes`): for every file, the sample rate, the sample count and the SHA-256
  of the decoded PCM (little-endian `int16`, no header), which is byte for byte the data chunk of the WAV it replaced. **A decoder must reproduce
  every line.** It was checked with ffmpeg and libsndfile; the box also checked all 1,779 files with `dr_flac.h` itself (v0.13.5, `drflac_open_file`
  then `drflac_read_pcm_frames_s16`): 0 mismatches. `tools/convert_flac.py` is the conversion and its check.
* The encoder wrote STREAMINFO with the total sample count, no tags, no seek table, no pictures.

## 2. What to build

### 2.1 Vendor dr_flac (public domain or MIT-0, David Reid / mackron)

* Source: `https://github.com/mackron/dr_libs`, file `dr_flac.h` (the single header), as of the latest commit that touched it when this brief
  was written, `09e1d68709127b32e74c0029e04198df6ee0b4b2` (2026-11-16, v0.13.5 "TBD" in its own header), SHA-256 of the file
  `bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546`. Fetch that exact commit's raw file
  (`https://raw.githubusercontent.com/mackron/dr_libs/09e1d68709127b32e74c0029e04198df6ee0b4b2/dr_flac.h`), check the hash, and if it does
  not match say so in the PR and pin whatever you fetched (commit and hash) instead. Do not use a tag (the repo's tags are for other libraries).
* Put it where the repo keeps vendored third-party code: look at `ext/` (it holds `ext/pulseman`) and at AGENTS.md / CONTRIBUTING.md for the rule,
  and follow it. Suggested: `ext/dr_flac/dr_flac.h`, `ext/dr_flac/LICENSE` (the two license texts, "ALTERNATIVE 1 - Public Domain
  (www.unlicense.org)" and "ALTERNATIVE 2 - MIT No Attribution", copied verbatim from the end of the header, plus the copyright line the
  header carries), and `ext/dr_flac/README.md` (what it is, the source URL, the commit, the SHA-256, "unmodified", and the build flags used).
  Do **not edit** dr_flac.h; if you must, say exactly what in the README of that folder.
* Credits: add dr_flac (David Reid, mackron, public domain / MIT-0) to the README's Credits and wherever the repo lists third-party code.
  Check `tools/check_names.py --check` and any license or file-list check the repo has (`docs/VANILLA.md` lists which folders are in `make
  VANILLA=1`: dr_flac is a host-side voice dependency and must be **out** of the vanilla build).
* Compile it in its own translation unit (`native/flacdec.c`: `#define DR_FLAC_IMPLEMENTATION`, the include, nothing else, with a one
  function wrapper if you like) so that `-Werror` and the repo's warning flags do not apply to third-party code (use `-isystem` /
  per-file flags in the Makefile, not a global flag change). Define `DR_FLAC_NO_OGG` (no Ogg-FLAC needed), and keep dr_flac's CRC checks on
  (do not define `DR_FLAC_NO_CRC`): a corrupt frame must be an error, not noise. Leave `DR_FLAC_NO_STDIO` undefined only if you use its stdio
  helpers; otherwise define it and supply the read/seek callbacks yourself (section 2.2). Add the new file to the `filter-out` list in the
  Makefile's vanilla `NATIVE` line (the line that already filters `voiceclips.c`), so `make VANILLA=1` links neither.

### 2.2 The loader (`native/voiceclips.c`)

* **Dispatch on the file's first bytes, never on the extension.** `fLaC` is FLAC, `RIFF` + `WAVE` is WAV, anything else is refused with
  "not a FLAC or WAV file". The CSV names `.flac` files; the loader must also accept a `.wav` name (the old folder, the old tests) and the
  existing `wav_check` / `wav_read` stay exactly as they are (same refusals, same text).
* **WAV fallback by name.** If the `game file` as named does not exist and its extension is `.flac`, try the same stem with `.wav` (and the
  reverse), so a folder with only WAVs, or an old folder with the new `clips.csv`, still plays. Say which file was used in the `--voice-log`
  line. `safe_path` must keep refusing anything outside the folder and must still allow `.flac`; apply it to both names.
* **Header check at load time, like `wav_check`**, but do not read a whole 500 KB file for 1,539 scouting rows at start-up: open the file
  with dr_flac's callback API (`drflac_open` over your own `read`/`seek` callbacks on a `FILE*`, which reads the STREAMINFO and skips other
  metadata, no allocation proportional to the file) or `drflac_open_file`, and require: channels == 1 ("not mono"), bitsPerSample == 16
  ("not 16 bit"), sampleRate == the role's rate ("the wrong rate"), `totalPCMFrameCount` known and non-zero ("empty": STREAMINFO may say 0 =
  unknown; refuse it, our files always carry the count), `totalPCMFrameCount` ≤ rate × 40 ("longer than 40 s", the same cap, checked before
  any decode or allocation), and the file's size ≤ a few MB cap (say 4 MB; the largest real file is 508 KB; masters are never loaded).
  Then store `samples = totalPCMFrameCount` in the row, like the WAV path stores it, so the 24 MB scouting cache accounting
  (`SCOUT_BYTES`) and the paragraph wait are computed from the decoded size exactly as before.
* **Decode** (`flac_read`, the twin of `wav_read`): `drflac_read_pcm_frames_s16` for exactly `samples` frames into a `malloc`'d `int16_t`
  buffer; the return must equal `samples` ("cut short" / "unreadable" otherwise, with the row refused or, for a scouting clip read later,
  treated as the disc's own clip exactly as an unreadable WAV is today); then check that **one more read returns 0 frames** (no extra
  data past the declared count: a lying STREAMINFO must not give a different length than the header says). Rink and highlights clips are
  decoded when the folder is found (as the WAV ones are read now, on the finder thread); scouting clips on the reader thread, only for the
  report being shown. Free the decoder on every path (no leaks under ASan/UBSan).
* The decoded `int16_t` samples are what the mixer already takes; do not change the resampler, gain, ducking or any mixer code. The
  clips must come out of the loader **bit-identical to the WAV path**: `pcm_sha256.csv` is the proof.
* All checks are for hostile files: every length validated before use, no arithmetic that can overflow `long` / `size_t` (compute the
  allocation as `(size_t)samples * sizeof(int16_t)` only after the cap), dr_flac is given only files within the size cap, and no
  dr_flac call happens on the game thread. A refused row gets one line on stderr (the first) and one in the `--voice-log` log with its
  reason, and affects no other row, like today.

### 2.3 `--voice-log` and a verification flag

* `--voice-log` / `VOICE_LOG=1`: the loading lines name the format (`flac` or `wav`) and, when the fallback by name was used, both names. The
  per-clip "said" lines keep their format (a test compares them) and gain nothing that depends on the format.
* New headless flag `--voice-verify FILE.csv` (host-side, only in non-vanilla builds, off in the game): after loading `--voice-clips DIR`,
  decode every row's file **fully**, print `VOICE VERIFY <path> <rate> <frames> <sha256 of the int16 PCM>` per distinct file, and exit 0
  only if every line of the given `pcm_sha256.csv` (the one in the folder) was seen with the same rate, frame count and hash, and no row
  was refused. Use the repo's SHA-256 if it has one (grep `native/` for it: the state / netplay code may); otherwise add a small public-domain
  SHA-256 inside `voiceclips.c` used only by this flag. The flag is how the gate checks the real 1,779-file folder: it must hold under `make golden-ubsan`.

### 2.4 Tests: `make voicetest` and `tools/voicetest.py`

Keep every existing check (a to f in its header) and make them run for **both formats**:

1. **Fixtures.** `tools/voicetest.py` builds its made-up clips as WAV today. Make it also build the same clips as FLAC without needing an
   external program: add a small pure-Python FLAC writer in the test (STREAMINFO with the total samples and MD5 zero or real, one frame
   per 4096 samples, **VERBATIM** subframes, correct CRC-8 of the frame header and CRC-16 of the frame; a second writer mode with **FIXED
   order-2 prediction and Rice partitions** is a bonus so the real predictor path runs). If `ffmpeg` is on the box, also encode some
   fixtures with it (`-c:a flac -compression_level 12`) and use them; the test must pass without ffmpeg. The sines the test generates must
   decode to the same samples as the WAVs they came from (assert it in Python first).
2. **Same behaviour, both formats.** Run the whole test once with the made-up folder in WAV and once in FLAC: the `--voice-log` "said" lines (minus
   the file names), the scouting waits in frames, and the `--wav` capture PCM hashes must be **identical** between the two runs.
3. **Hostile FLAC rows**, each refused with its reason and no effect on other rows, no crash, also under `make golden-ubsan` / ASan:
   stereo, 8 bit, 24 bit, wrong rate, STREAMINFO with 0 samples, total samples over 40 s, truncated file, a flipped bit in a frame (bad CRC),
   trailing data past the declared count, `fLaC` followed by garbage, an empty file, a WAV renamed `.flac` (accepted: dispatch is by content),
   a FLAC renamed `.wav` (accepted), a path with `..`, a missing file. A short deterministic fuzz (a fixed seed, 200 single-byte
   mutations of a good FLAC) must never crash or hang and must either load the same PCM or refuse.
4. **The fallback by name:** a row naming `x.flac` with only `x.wav` present plays the WAV; the reverse too; neither present is refused.
5. **The real folder** (`mods/voice-clips`, when present; skip with a clear message when it is not): `nhl94 --voice-clips mods/voice-clips
   --voice-log --voice-verify mods/voice-clips/pcm_sha256.csv` exits 0 (all 1,779 files, all 1,699 rows, 0 refused, every hash equal), and for
   every `kind` of every role one clip is said in a headless game as the original brief's section 5 requires (reuse that check). Time the decode
   of the longest scouting clip and report it; a 20 s clip should decode in a few milliseconds, far under one frame's budget on its thread.
6. **Frame for frame.** `make golden-check` with the option off is unchanged; with the voice on (FLAC folder, then WAV folder) the golden lines
   equal the off run (the existing check f). If `--base BIN` (a build without the feature) is used there, keep it working.
7. The vanilla build (`make VANILLA=1 nhl94`, `tools/check_vanilla.sh`) links no dr_flac and no voice code; show the check's output.

### 2.5 Docs

* `mods/voice-clips/README.md`: remove the "do not merge before the loader" warning and say the loader reads FLAC (and WAV).
* The repo README's voice-clips section and `docs/VANILLA.md` (host layer row): FLAC support, dr_flac, the new flag, the size (about 525 MB).
* `mods/voice-clips/CLAUDE_PROMPT.md` stays as the history of the first brief; do not rewrite it.

## 3. Order of work (one PR, separate commits; each commit passes the gates)

1. Vendor `ext/dr_flac` (header, license, README, credits, Makefile rule for its own object, vanilla filter). `make` and the vanilla build pass, nothing uses it yet.
2. Loader: dispatch, FLAC header check, `flac_read`, the fallback by name, log lines. The existing WAV tests pass unchanged.
3. `--voice-verify`, then `tools/voicetest.py` (fixtures, both formats, hostile cases, fuzz, real folder).
4. Docs.

## 4. Do not

* Do not re-encode, re-render or edit any clip, `clips.csv` or `pcm_sha256.csv` (if a hash disagrees, your decoder is wrong, or say what is).
* Do not change the mixer, the announcer, the scouting code, the roster matching, the toggle's default or any file under `src/`.
* Do not remove WAV support, and do not make the game thread wait on a file or a decoder.
* Do not add an encoder, a second decoder, a network call, or a dependency other than the single header. No force-push, no merge, no `main`.

## 5. Report in the PR

The gates' output; the vendored commit and hash; the decode check of the real folder (`--voice-verify`: files, rows, mismatches);
both formats' test results and the fuzz run; the decode time; what each refusal looks like in the log; every decision Abdul may want to
change (file size cap, how an unknown sample count is treated, the name fallback); anything that did not work. Say what you could not
run (for example, a real ROM or a headless game with the real disc) and do not claim a check that did not run.
