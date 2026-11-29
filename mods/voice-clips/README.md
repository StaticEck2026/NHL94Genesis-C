# Voice clips (new, original voices)

> **Credits:** built on [NHL94Genesis](https://github.com/abdulahmad/NHL94Genesis) by abdulahmad, with chaos, StaticEck, McMarkis (Mhopkinsinc) and Drezz, and special thanks to smozoma and kingraph. This folder is part of the C port built on that disassembly (the C, its runtime and its verification tools are by 1nput, [ninety-four](https://github.com/1nputs/ninety-four), MIT). See the repository README's Credits.

Voice clips for the teams and players the retail games never had: the 1993-94 rosters, the 2025-26 Opening Night, 2025-26
Trade Deadline and Current rosters, and the 2026 men's Olympic teams. Three voices, each an **original** voice made for this
project (blends of stock voices of the open Kokoro-82M text-to-speech model, Apache-2.0), in the style of the role. They are
not clones of anyone, and nothing in this folder comes from any game's audio, script or files.

| Role (voice name) | Replaces / adds | Clips | Game format |
| --- | --- | --- | --- |
| `rink-announcer` ("Walt Kerrigan") | NHL 95 PC's rink announcer: `<TEAM>.TEA`, `<TEAM>.FRM`, two penalty types, `4MIN.COR` | 45 | 11025 Hz, 16-bit mono |
| `highlights-host` ("Dale Whitmore") | NHL 95 PC's highlight host: `<TEAM>.RNK`, `.AWA`, `.HOM` | 75 | 11025 Hz, 16-bit mono |
| `scouting-host` ("Grant Ellery") | The Sega CD scouting report: welcomes, team write-ups, player write-ups | 1,539 | 16276 Hz, 16-bit mono |

## Layout

```
mods/voice-clips/
  clips.csv                      every clip: where it is used, the words said, its length, its files
  rink-announcer/game/*.wav      what the port plays (level matched, band limited, at the game's own rate)
  rink-announcer/master/*.wav    44100 Hz masters (rink and highlights only: the scouting masters are 2 GB and stay out)
  highlights-host/game|master/*.wav
  scouting-host/game/*.wav
  CLAUDE_PROMPT.md               the brief for implementing the clips in the port
```

`clips.csv` columns: `clip` (the list's name, `SEA.TEA`, `OPE/ANALW.PCM`), `role`, `kind` (`TEA FRM PEN COR RNK AWA HOM`, and
for the scouting host `welcome`, `team`, `player`), `set` (`modern sets`, `all sets`, `1993-94 Opening Night`, `1993-94 Trade Deadline`,
`2025-26 Opening Night`, `2025-26 Trade Deadline`, `Current`, `2026 Olympics`), `team` (the roster set's abbreviation), `slot` and
`number` (a scouting player's matchup slot, and his jersey number), `player`, `text said`, `length in seconds`, `game file`,
`master file` (paths from this folder). A file name is the clip name with `/` as `_` and `.PCM` dropped (`OPE/ANALW.PCM` is
`OPE_ANALW.wav`; `SEA.TEA` is `SEA_TEA.wav`).

## Scouting clip names

| Set | Welcome (the home team's) | Team write-up | A matchup starter |
| --- | --- | --- | --- |
| modern sets | `NOW/<TEAM>.PCM` | `OPE/`, `DEA/` or `CUR/` + `<TEAM>T.PCM` | `OPE/`, `DEA/` or `CUR/` + `<TEAM><slot>.PCM` (slots C LW RW LD RD G) |
| 1993-94 | (the disc's own) | | Opening Night `1993-94/<TEAM><slot>.PCM`, Trade Deadline `1993-94/<TEAM><slot>_TD.PCM` |
| 2026 Olympics | `OLY/<CC>.PCM` | `OLY/<CC>T.PCM` | `OLY/<CC><jersey number>.PCM` |

Players beyond the six of a matchup (the modern sets list first-line players the first scouting set did not cover) have rows with
slot `X`, clip names `OPE/<TEAM>X<n>.PCM`, `DEA/...`, `CUR/...`, and no jersey number: the port finds a player by his name. A
player who is in two sets with the same "last season" (Opening Night and Trade Deadline) uses one file, so two rows can name the
same `game file`; 32 rows reuse the file of the same player's existing clip in the other set. Their sources are in
EA-NHL-Tools (`Voice-Clips/generated/missing_modern_paragraphs.json`).

The Olympic coaches have no clip (`EA-NHL-Tools/Voice-Clips/missing/ron_barr_segacd_coaches_optional.csv`).

## Not in this folder

No retail clips are here, and the port needs the player's own copies for the words these clips do not replace (numbers, "goal
number", "take you now to"): NHL 95 PC's `XBRUCE2.VIV` and `XRBARR2.VIV`, and the Sega CD disc. The text, facts, scripts and
style sheets that made the clips are in EA-NHL-Tools (`Voice-Clips/generated/`). `CLAUDE_PROMPT.md` is the brief for
the port's side. The files here are mono 16-bit PCM WAV, about 830 MB in all (the Sega CD game files are about 805 MB of it).
