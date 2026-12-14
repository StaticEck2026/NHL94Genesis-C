# Difficulty ladder

How strong the computer team is: a ladder of steps from the cartridge's computer to a hard one, with its add-ons and a Custom step.

- The NHL 94 Genesis ROM's mod: difficulty (there a Difficulty line on the game setup menu, A on it opens its Difficulty page;
  here Game page rows).
- Game page, Gameplay > Computer > Difficulty ladder: Difficulty (RULE_DIFFICULTY: Original, 1 Human-like, 2 to 10 with 6 Pro
  and 10 All-Star, Custom), then the Custom difficulty page (as the ROM's Difficulty page, Abdul 2026-12-14): the Custom group and
  lean rows (RULE_DF_CUSTOM0 ...), greyed while Difficulty is not Custom, then Catch-up, Auto level, Referee leans (RULE_DF_CATCHUP,
  RULE_DF_AUTO, RULE_DF_REF; every step); and the Custom rating pages (RULE_DF_RATE0 ..., the port only). Original and off in every preset, which is the
  cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).
- Headless: `--rule difficulty=6`, `--rule df_auto=1`, ...; `--cpu-bench T [--cpu-bench-seed N]` plays both teams by the computer,
  team T (1 home, 2 visitors) the one the rows play for (the ROM's CpuBench).

What each step does is one table in `difficulty.c` (`df_table`, `df_group`: the ROM's DfTable and DfGroup, value for value). As
each player comes on the ice AttributeCalc makes each rating rating * 5 + his hot / cold form / 3; a step then changes
every grouped rating (Offence, Defence, Goalie, Speed) before the 0 to 30 limit, by the blended curve (`df_curve`): the
computer's rating goes part of the way up to 30 (low ratings rise most, stars stay the best), yours takes a curve cut (more off
low ratings) and then a share off what is left; defencemen and goalies change more than forwards. The computer's leans (Shoots,
Hits, Reacts, Stars) go on top for its team. The Custom step's group values follow Custom scaling (RULE_DF_SCALE, the Custom difficulty page's first row, as the ROM's Difficulty page's Scaling line): Blended (default) lifts +v / cuts -v as the steps' curve at strength v (`df_cus_curve`, the ROM's DfCusCurve), Flat adds them as they are; the leans and the every-rating rows are plain adds. The computer's team is the one without a pad against one
with a pad; two pad teams, or none, nothing changes.

## Files

- `difficulty.c`: the steps' tables; `df_add` (AttributeCalc, the ROM's DfAdd), `df_ref_base` (checkagr's penalty range, DfRefAgr),
  `df_game_start` / `df_game_end` (Auto level's steps in the save RAM, DfGameEnd), `df_rec_step` / `df_rec_text` (the user
  records' step, DfRecGoals / DfRecSaves / DfRecOpp), `df_season_at` (a new season's step and the standings' line, DfSeasonNew /
  DfSeasonGame / DfStandText), `df_pull_time` (the cpu mod's goalie pull, DfPullTime), `df_step`.
- `difficulty.h`: what the season and cpu mods call.
- The save RAM: the cartridge's layout (a byte on each odd address, MakeSRAMChecksum after a write) at LineDataBase + $100
  (+0 the exhibition step, +1 the playoffs', +2 the add-ons' bits, +3 the Difficulty row the steps were set from) and
  SRSeasonMark + 2 with the season mode (+0 the season's step, +1 the lowest played). Nothing is written while Difficulty,
  Catch-up and Auto level are off.
- In `src/` (one line each, under DF_ON() or the row's RULE()): crowd.c AttributeCalc, collide.c checkagr, hockey.c StartGame,
  setup.c PeriodOver_sp, cards.c UpdateTeamRecord, records.c PrintPlayerRecords. The cpu mod (`mods/cpu/cpu.c`) plays Human-like
  for step 1 and up, and the season mod (`mods/season/season_hooks.c` season_ext_at) calls `df_season_at`.
