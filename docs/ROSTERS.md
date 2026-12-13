# Rosters

> **Not in the menu now.** The game's menu has no Rosters page (it was taken out with the rule
> options that came from the PulseMan runtime): it plays the cartridge's rosters, and the Sega CD's
> teams through the overlay's **Sega CD rosters** row. The tools below (`--export-rosters`,
> `--extract-rom`, `--check-rosters`, `--pack-rosters`, `--rosters` on the command line) still work for
> development, and the file formats are as described. Where this page says to choose rosters on the
> menu's Rosters page, that is no longer possible.

Rosters are who plays: the teams, their players and ratings, lines, colours, logos, banners, centre
ice, the players' photos, and if you like the art every team shares (title screens, rinks, sprites,
fonts and the rest). The game plays the cartridge's own rosters unless you choose others on the
menu's **Rosters** page. Rosters are a folder of text files and pictures, so a spreadsheet and a
paint program are all you need to make them, or they can be taken from a community hack ROM.
Either way they can travel as one zip file.

- [Quick start](#quick-start)
- [Where rosters live](#where-rosters-live)
- [The folder](#the-folder)
- [The files](#the-files): [rosters.ini](#rostersini), [teams.csv](#teamscsv),
  [goalies.csv and players.csv](#goaliescsv-and-playerscsv), [lines.csv](#linescsv),
  [colours.csv](#colourscsv), [pictures.csv](#picturescsv), [playoffs.csv](#playoffscsv)
- [The art](#the-art)
- [Rosters from hack ROMs](#rosters-from-hack-roms)
- [Packages](#packages)
- [Records, saved states and online play](#records-saved-states-and-online-play)
- [The Rosters page](#the-rosters-page)
- [When something is wrong](#when-something-is-wrong)

## Quick start

Run these from the folder you play from (the game looks for `rosters/` there). Each needs the
cartridge: `--rom FILE`, or your dump in that folder as `NHL 94 (UE) [!].gen`.

```
# start from the cartridge's own rosters, to change as you like
./build/nhl94 --rom "NHL 94.gen" --export-rosters rosters/my-rosters

# or from another game's (below: "Starting from a game")
./build/nhl94 --rom "NHL 94.gen" --export-rosters rosters/sega-cd --from sega-cd
./build/nhl94 --rom "NHL 94.gen" --export-rosters rosters/nhlpa93 --from "NHLPA Hockey 93.bin"
./build/nhl94 --rom "NHL 94.gen" --export-rosters rosters/nhl95 --from "NHL 95.bin"

# or take a hack's rosters (read as data, never run)
./build/nhl94 --rom "NHL 94.gen" --extract-rom "NHL 2026 - 94 Edition v5.0S.bin" rosters/nhl2026

# check it: what holds, or what is wrong and on which line
./build/nhl94 --rom "NHL 94.gen" --check-rosters rosters/my-rosters

# make it one file to keep or send
./build/nhl94 --rom "NHL 94.gen" --pack-rosters rosters/my-rosters my-rosters.zip
```

Then start the game, press **Esc**, open **Rosters**, pick it with Left / Right and choose **Reset**.
A change of rosters takes effect at the next power on, so a game in progress is never changed under you.

## Starting from a game

A roster set is easiest to make from one that plays already. `--export-rosters DIR --from WHAT` writes one as a folder,
every file and picture of it, to change as you like:

| `--from` | The roster set |
|---|---|
| (none) or `cartridge` | NHL '94's own, from your cartridge |
| `sega-cd` | NHL '94 on the Sega CD: 31 players fewer, its lines, goalie and forward counts (the built-in set) |
| `1993-94-opening`, `1993-94-deadline` | the built-in 1993-94 sets |
| a NHLPA Hockey '93 ROM | its 24 teams and two All-Star teams, their players, lines and jerseys |
| a NHL '95 ROM | its 26 teams and two All-Star teams, their players, nicknames, arenas and lines |
| a hack ROM on the 32-team template | as `--extract-rom` |
| a ROM built with a league (NHL94Genesis's expansion mod) | the league it was built from (below: "A league in a ROM") |

The ROM after `--from` is read as data, never run, and only what this page lists comes out of it. A set from a built-in set
builds to that set exactly (the same checksum). Another game's is changed only where NHL '94 needs it:

- **NHLPA 93** rates the skills 0 to 15 where NHL '94 rates them 0 to 6, and its weights and fighting on scales of its own.
  Each rating is put on NHL '94's scale the way EA moved its players a year later: for every player on both cartridges,
  the NHL '94 rating most of them got for that NHLPA 93 rating (tools/leagues/fit93.py, `native/rosters93fit.inc`). Its
  handed bit is turned round (NHLPA 93's 1 is left). It has 7 line sets, 94's 8 less the first (no line changes: its
  first scoring line plays it). It has no logos, nicknames or arenas: a team shows its art team's (Long Island the
  Islanders', New York the Rangers', Tampa Bay's, Minnesota Dallas's logo with its own name, North Stars, and arena,
  Met Center). Ottawa has one goalie, as in NHLPA 93.
- **NHL 95** paints its players in another order of colours (its own sprites), so a team wears its art team's NHL '94
  jerseys. Its players' NHL 95 ratings are on NHL '94's scale already.
- The team ratings (the cards', the matchups') are reckoned as the cartridge's own are: the average overall of a team's best
  goalie, its 7 best forwards and its 2 best defensemen (each of the cartridge's teams comes out within a point or so of
  its own).
- NHL '96 and '97 keep their rosters another way and are not read.

The same folders build a cartridge ROM with more teams: NHL94Genesis's expansion mod (its `npm run league:new` writes these
with this tool, and `npm run league:check` lists every rule a set breaks for a cartridge).

### A league in a ROM

`build/romleague ROM SET OUT_DIR` (the expansion mod's build) ends the league it writes with a **league directory**: the
text `NHL94LEAGUEDIR`, a version word, its length, then the counts (teams, playoff teams, draws, whether it has a season,
the power-on teams, the screen after the EA logo's two places, the season's first day) and where each of its tables and
shared pictures is (`native/native.h` `struct league_dir`, `tools/romleague.c`). Its addresses below $100000 are moved with
the cartridge's code like the league's others. NHL94Genesis's build also keeps the league folder's own text files in the
ROM (its `tools/league/files.js`: `NHL94LEAGUEFILES`, a version word, the length of a zip of `rosters.ini` and every
top-level `.csv`; `LEAGUE_FILES=none` leaves them out).

`--from BUILT.bin` (and `build/romleague --export NHL94ROM BUILT.bin DIR`) finds the directory (`romsrc_league`) and writes
the league back: its teams, players, ratings, lines, colours, logos, banners (the top bar's and the setup screen's as the
build drew them), centre ice crests, photos and playoff draws from the ROM's tables, then the kept files over them, word
for word, each photo under the name its `pictures.csv` gives it. Without the kept files what the cartridge's tables do not
hold comes out as they say it: positions F and D, conferences from the draws' sides, no PC jerseys, divisions or schedule.
Full-colour art (`art/logos/rgba`, `art/ice/rgba`, `art/photos/full` ...) is never in a ROM.

Each version: a reader takes every one up to its own (`LEAGUE_DIR_VERSION`, the files' version 1) and refuses a newer
directory by name (update the tools); a newer files block is left out with a note. A change to what either holds raises
its version, and the reader keeps reading the older ones.

## Where rosters live

In `rosters/`, beside the game (the folder you run it from), or anywhere you like. Each set of rosters is
a folder, `rosters/NAME/`, or a package, `rosters/NAME.zip`, which plays as it is with no
unpacking. The game lists what is in `rosters/` when it starts; rosters anywhere else are found
from the Rosters page: choose **Files**, and in the browser that opens (in `rosters/`), go to the
rosters' folder and choose **Use this folder**, or choose their `.zip`. They join the list, and the
settings file keeps their path, so they are there the next time too. The folder's (or package's) name is
how the game, the settings file (`rules.rosters = NAME`, or the path) and their records know them;
the name the menu shows is the one in their `rosters.ini`. `cartridge` is the cartridge's own and cannot
be a folder's name. The list holds 31 sets of rosters besides the cartridge's.

Rosters in `rosters/` that will not read are left off the list. The Rosters page's note says how
many were left out, and the terminal the game was started from says why ("... (not in the menu)").

## The folder

```
rosters/my-rosters/
  rosters.ini          its name, how many teams play for the cup (optional)
  teams.csv           the teams (needed)
  goalies.csv         the goalies (needed)
  players.csv         the skaters (needed)
  lines.csv           the lines (optional: made from the roster's order)
  colours.csv         the teams' colours (optional: their art teams')
  pcjerseys.csv       the jerseys' colours for NHL 95 PC's sprites (optional: the art teams')
  pictures.csv        which player cards have photos (optional)
  playoffs.csv        the playoff draws (optional: made from the conferences)
  divisions.csv       each team's division (optional: a season of the set's teams)
  format.ini          the season and playoff format (optional: today's NHL)
  schedule.csv        the regular season's games (optional: a season of the set's teams)
  art/                pictures of the rosters' own (all optional)
    logos/ABBR.png      a team's logo
    logos/rgba/ABBR.png its logo in full colour (the main menu)
    logos/dark/ABBR.png its logo in full colour for black (the score box); ABBR_alt1.png ... its alternate jerseys' crests
    ice/rgba/ABBR.png   its centre ice in full colour (Centre ice logo: Realistic)
    ice/text/ABBR.png   the arena's name round it (Centre ice arena text)
    ice/line/ABBR.png   that season's centre red line (Centre red line: Realistic)
    banners/ABBR.png    a team's name banners
    ice/ABBR.png        a team's centre ice
    photos/NAME.png     a player's photo
    photos/colour/NAME.png  the same photo in Genesis colours (optional)
    photos/full/NAME.png    the same photo in full colour (optional): the master the others are made from
    photos/full48/NAME.png  the master at the game's size, 48 x 48, every colour kept (optional; made by photoderive)
    photos/cart/NAME.png    the same photo in a cartridge's 15 colours (optional)
    game/NAME.png       art every team shares (NAME.bin beside it: the hack's own bytes)
```

`ABBR` is a team's abbreviation from `teams.csv`; `NAME` in `photos/` is the name
`pictures.csv` gives it; `NAME` in `game/` is the game's own name for the asset (below).

## The files

The CSV files open in any spreadsheet. The rules for all of them:

- The first row names the columns. Columns may come in any order; columns the game does not know
  are ignored, so you can keep notes in your own.
- Empty rows, and rows whose first cell starts with `#`, are ignored.
- Text is plain ASCII; `\xNN` writes any other byte. A cell with a comma in it goes in double quotes.
- Files name a team by its abbreviation (the `team` column of `teams.csv`), and a player by his
  number, or by his name where two of a team's players wear one number.

### rosters.ini

```
name = My Rosters
playoff_teams = 26
hiscore_screen = 14,3 16,16
team1 = MTL
team2 = LA
```

| Key | |
|---|---|
| `name` | the name the menu and the Rosters page show (at most 63 letters). Missing: the folder's name |
| `playoff_teams` | how many teams play for the cup: the first that many in `teams.csv` (18 to 32). The rest, like the cartridge's All-Star teams, play single games only. Missing: all of them, at most 32 |
| `hiscore_screen` | where the screen after the EA logo puts its two pictures: column,row (0-39, 0-27) of its logo, then of `HiScoreImg`. Missing: the cartridge's 14,3 16,16. The hacks draw a whole screen there, at 0,0 0,0 |
| `team1`, `team2` | the setup screen's Team 1 (home) and Team 2 at power on, by abbreviation (the `team` column of `teams.csv`). Missing: the cartridge's teams 12 and 11 in `teams.csv`'s order (Montreal and Los Angeles in its own, the 1993 Cup final). Every power on starts on them (`setup.ini` keeps only the settings, never the teams) |

Lines starting with `#` or `;` are comments.

### teams.csv

A row a team, in the order the game lists them (the first `playoff_teams` play for the cup).
Rosters have 18 to 63 teams (the save RAM's room: the cartridge's 28 and 35 more). At most 32 play for the cup.

| Column | | Range |
|---|---|---|
| `team` | its abbreviation: how the other files name it (unique) | 1-3 letters |
| `city` | the city, on the setup screen and the banners | up to 17 letters |
| `nickname` | the team's name: Penguins, Oilers | up to 14 |
| `arena` | the arena the announcer names | up to 26 |
| `conference` | the side of the playoff draws it plays on, when `playoffs.csv` gives none | up to 15 |
| `art` | the cartridge team whose logo, banners and colours it shows where it has none of its own: `ANH BOS BUF CGY CHI DAL DET EDM FLA HFD LA MTL NJ NYI NYR OTW PHI PIT QUE SJ STL TB TOR VAN WSH WPG ASE ASW` | (its own abbreviation when empty) |
| `rating` | the team rating its cards and the matchups show | 0-99 |
| `offense`, `defense` | how its other playoff games are simulated: the higher its offense, the more it scores; the higher its defense, the more it lets in | 0-7 |
| `pp`, `pk` | what its skaters' ratings gain on the power play, and lose killing a penalty | 0-15 |
| `home`, `away` | what its skaters' ratings gain at home, and lose away | 0-15 |
| `songs` | the organ's 6 songs, numbers with spaces between | 0-255 each |
| `banner` | the name on its banners when not its city (letters, digits, `.`, `-`, spaces) | up to 16 |

An empty number takes the art team's. A team whose city is not its art team's gets banners of its
own, its city in the cartridge's own lettering on its art team's colours, unless it has a picture
of its own for them (`art/banners`) or a `banner` name.

### goalies.csv and players.csv

A row a player. `goalies.csv`: `team`, `number`, `name`, the 14 ratings, `start`.
`players.csv`: `team`, `pos`, `number`, `name`, the 14 ratings.

| Column | | Range |
|---|---|---|
| `team` | his team's abbreviation | |
| `pos` | (skaters) `F` or `D`; `C`, `LW`, `RW`, `LD` and `RD` too | |
| `number` | his number | 0-99 |
| `name` | his name (the roster screen has room for about 19 letters) | up to 24 letters |
| `start` | (goalies) how often he starts | 1-15 |

The 14 ratings, 0 to 15 each, named as the game's roster screen labels them:

| Skaters | Goalies |
|---|---|
| `weight` | `weight` |
| `agility` | `agility` |
| `speed` | `speed` |
| `off_awareness` | `off_awareness` (shown by no screen) |
| `def_awareness` | `def_awareness` |
| `shot_power` | `puck_control` |
| `checking` | `unused1` (used by nothing) |
| `handed_fighting` (bit 0: right handed; bits 1-3: fighting) | `glove_hand` |
| `stick_handling` | `unused2` (used by nothing) |
| `shot_accuracy` | `unused3` (used by nothing) |
| `endurance` | `stick_right` |
| `shoot_or_pass` (how often the computer shoots rather than passes; the community calls it roughness) | `stick_left` |
| `pass_accuracy` | `glove_right` |
| `aggressiveness` | `glove_left` |

A team has 1 to 4 goalies (NHLPA 93's Ottawa has one), 9 to 15 forwards, 6 to 15 defensemen, and 26 players at most. The
game's overall rating for a player (on his card, and the Rosters page's) is worked out from these
the way the cartridge does.

### lines.csv

A row a team's line: `team`, `line`, then the roster place of each position: `G`, `LD`, `RD`,
`LW`, `C`, `RW`, `X` (the extra attacker). A row fills only its own positions:

| Row | Positions | What the game does with it |
|---|---|---|
| `F1`, `F2`, `F3` | `G`, `LW`, `C`, `RW`, `X` | forward lines 1 to 3, with the goalie and the extra attacker |
| `F4` | `LW`, `C`, `RW` | forward line 4: played only with 4 lines (the Game page's **Lines** on *4 lines*, the ROM's fourlines mod) and Line Changes On. A team without it gets the three best forwards on no other line |
| `D1`, `D2`, `D3` | `LD`, `RD` | defence pairs 1 to 3 |
| `OFF` | all | the line that plays the whole game with **Line Changes Off** |
| `PP1`, `PP2` | all | the power play units |
| `PK1`, `PK2` | all | the penalty kill units |

With 3 lines (the cartridge) each forward line plays with its own pair: the cartridge's A, B and C lines are F1 with
D1, F2 with D2 and F3 with D3. With 4 lines the forward lines roll F1 to F4 and the pairs rotate under them, a new
pair with each new forward line. A forward line and its pair go together: `F2` without `D2` is refused.

Each cell is a player's number, or his name where two share a number; empty is nobody. A team with no
lines gets them made from its roster's order.

Also read, the same lines in the game: the cartridge's eight sets by name (`OFF`, `SC1`, `SC2`, `CHK`, `PP1`, `PP2`,
`PK1`, `PK2`; `SC1` = `F1` and `D1` in one row), and older files (before December 2026, no `OFF`, `F1` or `D1` row)
that named the eight `SC1`, `SC2`, `CHK`, `PP1`, `PP2`, `PK1`, `PK2` and `L8`, one place off: their `SC1` was the line
changes off line and their `L8` the second penalty kill unit. Exporting writes today's rows.

### colours.csv

A row a palette: `team`, `palette`, `colours`. The palettes are `home` and `away` (the jerseys,
and the players' sprites in them), `logo` (the logo's own), `matchup` and `matchup2` (the matchup
screens). `colours` is 16 Genesis colour words with spaces between, the way the console stores
colours (`0BGR`, each of B, G and R an even digit 0-E): `0EEE 0666 0000 024E ...`. A palette not
given is the art team's. A logo picture of the team's own brings its own `logo` colours.

`alt1` ... `alt8` (optional, in that order) are a team's alternate jerseys, as `home` and `away` are; the optional
`name` column names one on the select-sides screen (`Stadium Series`, at most 23 letters; empty: Alternate,
Alternate 2 ...). They are there for an extension that offers jersey choices on the select-sides screen
(native/ext.h `ext_jerseys`; docs/EXTENSIONS.md). They change the picture only, so they are not in the rosters' checksum. In the jerseys, colours 3-5 are the pants
(edge, shade, main), 8 and 9 the stripes (shade, main), 10 the second stripe, 11-13 the jersey (light, main, dark);
0-2, 6, 7, 14 and 15 are the helmet's edge, skin, stick and shadow, best left as the art team's.

Other seasons' jerseys: with `rosters_set_other_seasons` on (an extension's row: "Alternate jerseys, any season"), a team's
alternates go on with its jerseys from the other roster set folders beside this one (the rosters folder; newest `order`
first) that this set does not already have: a jersey with both a `colours.csv` and a `pcjerseys.csv` row, every PC colour
more than 6 (of 255) from each of the team's own in some channel (or other cartridge colours, where the team has no PC ones),
up to 8 alternates in all. Each is named with its season, from that set's `rosters.ini` name ("Away 2025-26"), and takes
that set's crest (`art/logos/dark/ABBR.png`, or `ABBR_altN.png` for its alternate). The picture's only, as alternates are.

### pcjerseys.csv

The jerseys for the Game page's **PC sprites** (NHL 95 PC's skaters): a row a jersey, `team`, `jersey` (`home`,
`away`, `alt1` ...: the `colours.csv` jerseys), `record` (`home` or `away`: which of the art team's NHL 95 PC
records, HOMEPALS.BIN or AWAYPALS.BIN, it recolours) and `colours`: 112 colours `RRGGBB` with spaces between, the
PC sprites' colour numbers 0x90 to 0xFF in order (the uniform's parts, each in one shade). A team without a row for
the jersey it wears keeps its art team's PC colours.

### pictures.csv

Which players' cards have photos: `team`, `number` (or the player's name), `picture`. `picture`
names a photo of the rosters' own (`art/photos/NAME.png`), or one of the cartridge's by its label
(`CardMarioLemieux`, `NoPicSkater1` ...). A team has up to 32. A player with none gets the
cartridge's blank card.

### playoffs.csv

The draws a playoff starts from, a row of 16 team abbreviations each: the first 8 one side of the
bracket, the last 8 the other. Give a power of two rows (1, 2, 4 ... 32); the game picks one.
Without the file, draws are made from the playoff teams' conferences (two of them, 8 or more
teams each; else from all of them).

### divisions.csv, format.ini and schedule.csv

The league's own season (season mode, and the cartridge's expansion build with its season): any number of teams from 2 to 32
(the first `playoff_teams`), in its own divisions and conferences, its own number of games and its own playoff format. A set
without them plays today's NHL (32 teams, 2 conferences of 2 divisions, top 3 and 2 wild cards). `--export-rosters` writes
them for NHLPA 93's (1992-93) and NHL 94's (1993-94) leagues; the Studio's League editor (Format, Divisions and Schedule
tabs) makes them for any league.

`divisions.csv`: a row a team, `team`, `division`, `conference` (`west` / `east` read as Western / Eastern).

`format.ini`:

```ini
[season]
name = 1993-94 NHL
games = 84                 ; each team's games (schedule.csv's, said if they differ)
overtime = tie             ; tie (the cartridge's: ties, a 10:00 overtime), tie-otl (a 5:00 overtime, then a tie; a loss in it
                           ; is a point) or shootout (a 5:00 overtime, then a shootout)

[conferences]              ; each conference's divisions in the standings' order (1 or 2 conferences, 1 to 3 divisions)
Eastern = Northeast, Atlantic
Western = Central, Pacific

[playoffs]
teams = 16                 ; the cartridge plays 16
division_spots = 1         ; places each division is sure of
seeding = conference       ; conference: top 8 a conference; division: each division's bracket (top 3 + wild cards, or top 4);
                           ; league: the top 16 overall
division_winners_first = yes   ; the division winners take the top seeds (seeding conference)
bracket = reseed           ; reseed: the best left plays the worst left after each round; fixed
series = 7,7,7,7           ; each round's best of 1, 3, 5 or 7 (the final 7 or 1)

[rules]                    ; the league's game rules (optional: the cartridge's own)
faceoff_dots = 0           ; 1: faceoffs on the nine dots (centre after a goal, the offending team's end after a penalty)
icing = touch              ; touch (the cartridge's) or hybrid (called at the goal line, by who is nearer the dots)
rink = cartridge           ; the rink's markings: cartridge, solid or modern (today's end zones); left out: the player's
arenas = 0                 ; 1: Boston Garden, the Aud and Chicago Stadium shorter (the arenas mod); left out: the player's
lines = 3                  ; 3 or 4 forward lines (NHL 95 PC's 4); left out: the player's
```

`overtime = shootout` (the LEAGUE=32 season, 2005-06 on): a regular season game tied after regulation plays a 5:00
overtime, then a shootout of 3 rounds and sudden death; a loss in either is an overtime loss (a point). The standings say
`W L OT`; the save keeps it in the ties' place (no ties in such a league). A human game's shootout is played as its own
game straight after (the season saves it as the home team's win until it is over); simulated games go to overtime or a
shootout at random. The shootout's goal counts in the score and the standings, not in the players' or goalies' stats.

`overtime = tie-otl` (the LEAGUE=32 season, the NHL of 1999-2005): a regular season game tied after regulation plays a 5:00
overtime and stays a tie if nobody scores. A tie is a point, and so is a loss in overtime. The standings say `W L T OTL Pts
GP` (L is losses in regulation; games remaining are left out for room); a team's stats page says `W,L,T,OTL,Pts`. The save
keeps all losses in the record's L byte and each team's overtime losses in a byte past the old end of the save, so a save
made before still opens. Simulated ties go to overtime and are won there 40% of the time.

`[rules]` switches game mods that belong to a league: a ROM build from the league ticks the matching mods (NHL94Genesis
`tools/league/rules.js` reads them), and the 2013-today format has faceoffs on the dots, hybrid icing, the modern rink
and 4 lines. The port's Game page rows that come with the roster offer *League's* first: *Faceoffs on the dots* and *Icing*
(Fixes > NOSE4Web), *Rink lines* and *Arena rinks* (League's in every preset) and *Lines* (League's in Cartridge and Sega
CD, 4 lines in Recommended). League's plays what the roster set's `format.ini` says, the cartridge's where it says nothing.

The limits are the cartridge's: 2 to 8 teams a division, at most 6 divisions, division names up to 14 letters and
conference names up to 20. `--check-rosters` and the build (`npm run league:check`) say which rule a league breaks.

`schedule.csv`: a row a game in date order, `date` (YYYY-MM-DD), `away`, `home`, each one of the season's teams.

### National teams

A roster set may have national teams after its playoff teams (the 2026 Olympic men's teams: `CAN`, `USA`, `SWE`,
`FIN`, `CZE`, `SUI`, `GER`, `SVK`, `LAT`, `DEN`, `ITA`, `FRA`); they play exhibition games, never the playoffs. The
game's playoff hooks (`src/game.h`: `new_playoffs_hook` ...) let an extension run a tournament of its own with them
(docs/EXTENSIONS.md). The playoff
screen has room for 49 teams' banners of their own; past that, only the playoff teams' are loaded there.

## The art

Everything under `art/` is optional: a team with no picture shows its art team's. The pictures are
PNGs, written by `--export-rosters` and `--extract-rom` in the colours they show in, so you can draw
over them in any editor.

| Picture | Size | Colours |
|---|---|---|
| `logos/ABBR.png` | 48 x 48 | the team's own 15, and 0 for clear |
| `logos/rgba/ABBR.png` | 48 x 48 | any (RGBA, clear round it): drawn over the game's logo wherever it shows, at the game's own pixels, blended into what is behind it (the setup screen's white) |
| `logos/dark/ABBR.png` | 48 x 48 | any (RGBA): the logo for a black background (the score box) |
| `logos/dark/ABBR_alt1.png` ... `_alt3` | 48 x 48 | any (RGBA): the crest of the `colours.csv` jersey alt1 ... alt3, for the score box while the team wears that jersey; none: its logo |
| `banners/ABBR.png` | 88 x 32 | the top half: the playoff bracket's and the game's top bar's banner, colours 0-63 (four lines of 16, one line to each 8 x 8 cell); the bottom half: the setup screen's banner, colours 64-79 (65-68 are the team's own) |
| `ice/ABBR.png` | 48 x 32 | the home team's colours (palette line 2); only the centre ice is read back, the rest shows where it goes. An indexed PNG whose palette is the crowd's (line 1 in play: `EE8 CCC 888 444 222 08C 06A 000 822 600 042 020 04A 006 66A 246`) is drawn in the crowd's line instead, the same in every game (an All-Star Game's: `mods/expansion/crowdice.c`; the ROM keeps it as the first byte of the team's centre ice picture, 1) |
| `ice/turned/ABBR.png` | 48 x 32 | same as `ice/`, turned as the arena paints it (`romleague --ice turned`) |
| `ice/full/ABBR.png` | 48 x 32 up to 128 x 128 | full-circle crest in the home palette (`romleague --ice full`), centred on the stock 48 x 32 box: packed as `ART_ICE_FULL` (main + `$6F0` + `$7C0` tiles and map patches; NHL94Genesis `docs/CENTRE_ICE_ROM.md`). A 48 x 32 picture is 24 main tiles only; larger circles use `art_ice_make_full` (up to 65 + 16 + 32 tiles; a tile already packed mirrored is reused with the map's flip bits). Colours 16-31, a cell all of them, are the rink's line 0 (its red line where the jersey has none): those cells stay on line 0 and their tiles go to `$7C0` only (header byte 1 bit 1). A cell of nothing but colour 16 is the ice in a changed cell (the stock circle cleared inside a bigger logo ring): it gets one shared blank tile on the home line. NHL9XStudio `tools/ice-full.js` makes these pictures. The forward rink's patches are followed by the reverse angle's (the same cells turned round, both flips set). In the game the Game page's **Centre ice crest** row (`rules.ice_crest`: Upright, Turned as arena, Realistic, Realistic + text) picks `ice/`, `ice/turned/`, `ice/realistic/` or `ice/full/` when the roster set is built, and `mods/expansion/icefull.c` draws a whole circle as the ROM's expansion mod does. |
| `ice/rgba/ABBR.png` | up to 128 x 128 | any (RGBA): with the Game page's **Centre ice logo** on Realistic, drawn centred on the game's own centre ice at the game's own pixels, under the players and the rink's lines, faded a little into the ice (white ice too); the faceoff circle's ring in it is drawn over the game's own (116 x 94: the ring 84 x 68 at its outside, the lettering round it) |
| `ice/text/ABBR.png` | as `ice/rgba` | any (RGBA): the arena's name and the marks round the centre ice, over `ice/rgba` with **Centre ice arena text** on |
| `ice/line/ABBR.png` | up to 256 x 6 | any (RGBA): the centre red line along the rink, centred on the centre dot, its top row the benches' side (the game's 4 rows and its dithered row each side, all replaced); with **Centre red line** on Realistic, in place of the game's own from the boards to the boards and through the logo |
| `photos/NAME.png` | 48 x 48 | 8 shades of grey (a picture in colour is turned into them by its brightness) |
| `photos/colour/NAME.png` | 48 x 48 | any (made: the grey photo's 8 Genesis greys with the full photo's colour on them, as the cartridge's colour faces): shown in place of the grey one with the Game page's **Colour player photos** on *Genesis colours* (no PC files needed); one that cannot be read is left grey |
| `photos/full48/NAME.png` | 48 x 48 | any: the full-colour photo at the game's size, as `tools/photos/photoderive.js` makes it from `photos/full` (each pixel the average of those it covers). Shown with **Colour player photos** on *full colour*; read in place of `photos/full` when there |
| `photos/full/NAME.png` | square, 48 x 48 or more (made: 96 x 96) | any (RGBA: transparent parts over a plain dark background; the tools put the 1990s studio backdrop behind a cut-out player themselves): with **Colour player photos** on *full colour*, made 48 x 48 (each pixel the average of those it covers) and shown in place of the grey one; a photo without one shows its `photos/colour` one |
| `photos/cart/NAME.png` | 48 x 48 | any (made: at most 15 colours on the Genesis grid, one palette line as a real cartridge shows: 3 for the studio backdrop, 12 for the player, ordered dither): with **Colour player photos** on *cartridge colours*, shown in place of the grey one; a photo without one shows its `photos/colour` one |

The photos of a player are made from one picture by `tools/photos/photoderive.js` (Node, nothing to install), the
one way every tool makes them (the set tools, and a copy in the Studio league editor): `photoderive.js import PICTURE.png
art/photos NAME [x,y,size] [--seed N]` frames any picture (a square crop: given, or the middle) on the 1990s studio
backdrop (a mottled slate or charcoal canvas; N, the player's id, picks its clouds) into `full/NAME.png` and makes the
others from it; `photoderive.js derive art/photos [NAME ...]` makes `colour/`, `cart/` and the grey ones again from `full/`. The
grey one is the picture's brightness stretched (1st to 99.5th percentile) and ordered-dithered into the 8 greys; the
Genesis colour one is those same greys with the full photo's colour put on them (the cartridge colour-card mod then
reduces it to the 15 colours of a palette line); the cartridge one is the full photo in one palette line's 15 colours,
3 kept for the backdrop (found by comparing with the backdrop it was made on, seeded by the id in `P<id>`) so the face
gets the other 12. `tools/photos/test.js` checks it gives the same bytes.
| `game/NAME.png` | the asset's own | the asset's own |

The full-colour pictures show only with their options on (the Game page): **Full-colour logos** for `logos/rgba`
(on in the Recommended preset), **Centre ice logo: Realistic** for `ice/rgba` (Recommended). The score box takes
`logos/dark`. The cartridge's own rosters, the Sega CD's and the built-in 1993-94 ones have their realistic centre ice in
`rosters/centre-ice/1992-93/ABBR.png` and `rosters/centre-ice/1993-94/ABBR.png` (ABBR the cartridge's team: ANH, BOS ... WPG),
in the player's own folder.

How a picture is read back: an indexed PNG keeps each pixel's palette place, so an editor that
leaves the palette as it is (most do) changes nothing you did not draw. A PNG that is not indexed,
or whose palette changed, is matched colour by colour to the colours that screen has; when a pixel
is none of them, `--check-rosters` says which colour and where.

`game/` holds the art every team shares, by the game's own names:

| | |
|---|---|
| Title and intro | `TitleScreenImg`, `TitleImg`, `NHLShieldImg`, `PAlogoImg`, `EASportsMap`, `HiScoreImg` |
| Setup and menus | `GameSetUpMap`, `GameSetUpMap2`, `SetupMenuMap`, `SetupFramerMap`, `LogoBoxMap`, `ScoutMap`, `RonBarrMap`, `PlayerCardsScreenPic`, `PicturePalette`, `ReplayMap` |
| The rink and arena | `Rinktilelist`, `RevRinkTilelist`, `HorRinkMap`, `ArenaGfxBank`, `CornerLogoMap` |
| In game | `ScoresMap`, `EASNmap`, `EnergyBarMap`, `FaceOffMap`, `FramerMap`, `Arrowsmap`, `RefsMap`, `RefMap2`, `HotIconMap`, `ColdIconMap` |
| Fonts | `BigFontMap`, `SmallFontMap`, `PrintFont2Map` |
| Sprites | `Sprites` (a sheet of the players' tiles), `CrowdFrameList`, `ZamFrameList`, `FaceOffSprites`, `PlayoffSprite` |
| Blank cards | `NoPicSkater1`, `NoPicSkater2`, `NoPicGoalie1`, `NoPicGoalie2` |

A shared picture is taken back through its own map: the screen is made of 8 x 8 tiles, and a tile
it shows in two places must look the same in both (`--check-rosters` says where it does not). Its
tile order, and the sprites' frames, stay as they were. A `NAME.bin` beside a picture is the asset
as the game reads it (a hack's own, gathered from wherever the hack put it); the picture is drawn
from it and taken back into it.

## Rosters from hack ROMs

`--extract-rom` reads a community hack made on the 32-team template (NHL 94 2025, NHL 2026 94
Edition, the 30th Anniversary Championship Teams and the like) and writes its rosters as a folder:
teams, players, ratings, lines, playoff draws, colours (the jerseys too, with its player sprites)
and all its art, logos to photos to the shared art it has of its own. The hack is only read, never
run, and stays yours: nothing from it goes anywhere but that folder.

Its code is not taken, so what a hack changed there is not either: its own gameplay, its photo
carousel's order, a new menu line (the 2026 edition's Fighting), its own period lengths, its
settings' defaults (line changes on, say). Nor are its menu and announcer texts: hacks reword them
to suit their own code (the 30th Anniversary's "Leave Off!" for user records, which work fine
here), so they could not be taken safely. Some of what a hack's code shows is taken as data:

- where the screen after the EA logo puts its pictures (`hiscore_screen` in `rosters.ini`);
- the setup screen's banners: the template has one HOME label for every team (its code makes an
  AWAY beside it), so each team gets its own name there instead, in the cartridge's lettering.

The 2025 hack also moves its in-game boxes (the goal, injury, three stars, penalty shot and
shootout boxes, the scoreboard) about 7 columns right, as for a screen 320 wide. Those places are in
its code too and are not taken; the game's own wide rink view is a game rule instead.

### Known issue: NHL 94 2025's ratings play as the cartridge's 6 at most

The cartridge rates a player's skills 0 to 6, and the game plays a rating as five times it, at most
30, a hot or cold streak added (`AttributeCalc`): so a 7 or more plays as a 6, but for a streak,
which it is further from. NHL 94 2025 (`[h] 2025 AC v3.9`) rates on a wider scale of its own, for
its own code: all of its 704 skaters past 6 in agility, shot power and shot accuracy (speed up to
10, shot power up to 14), most in their awareness, stick handling and endurance, and all of its 96
goalies past 6 in every rating a goalie has. Its code is not taken, so here those ratings play as
the cartridge reads them: every rating past 6 the same as a 6, and its players far more alike than
its authors meant. Its cards' overall ratings come out 99 for many of them (the game's reckoning
stops there), and the roster screen's numbers run over (8 to 14 show as 25). The Rosters page orders
such ratings by the rosters' own numbers and shows those (see below). Its teams, lines, colours and
art are as the hack has them; only how far its ratings reach is lost. A game rule that reads a
wider scale would be the way to play it as meant; there is none yet. The other hacks here rate on
the cartridge's scale (the 30th Anniversary's has three aggressiveness ratings past 6).

## Packages

```
./build/nhl94 --rom "NHL 94.gen" --pack-rosters rosters/my-rosters my-rosters.zip
```

puts the rosters' files in a zip that any unzip tool opens. A package in `rosters/` plays as it is.
The same folder always makes the same package, byte for byte, and the package must build the
folder's rosters exactly: `--pack-rosters` checks, and prints the package's checksum and the
rosters'. A package from someone else is only read: every name, size and checksum in it is
checked before anything is taken from it, and its pictures and files are checked as a folder's
are. The NHL 2026 edition's whole rosters, every photo included, pack to about 1.7 MB.

## Records, saved states and online play

Each set of rosters keeps its own battery save (its user records and record holders, team and crowd
records, and edited lines), in a file named after its folder (or package) beside the cartridge's:
`out/nhl94-my-rosters.srm`. Two sets of rosters in folders of one name, in different places, share it.

A saved state remembers its rosters' checksum and plays on only with those rosters: change the
rosters' files (or extract them again) and their old states will not load. A new version of the game
can reckon the rosters' checksum another way, and then their states from before will not load either
(the cartridge's own rosters keep their states). The Autosave is a state too.

Online (README.md, "Online play") the rosters are the host's: their package (a folder's files packed
as `--pack-rosters` packs them, or the package as it is) goes to every other machine before the
game starts, and each builds them from those bytes, so no one else needs a copy and all play the
same rosters to the byte. The save RAM is a new cartridge's on every machine, and no one's save file
is written, during the session or after it: records go online in a state, which the host loads for
everyone (one of the session's rosters: a state of others is refused, as a guest has only the
host's).

## The Rosters page

Esc, **Rosters**: the line to choose rosters, and under it what the chosen one holds:

- **Files**: the cartridge's own, or its folder or package (and the package's size). Choose it to
  find rosters anywhere on disk;
- **Teams**: how many, and how many play for the cup;
- then a line to step through sixteen pages of them with left and right (the page stays as you
  choose other rosters, to compare them). Each is of the teams that play for the cup, a player
  the All-Stars repeat counted once:
  - **Best skaters**, **Best goalies**: the top ten by the overall rating their cards show
    (worked out the way the cartridge does, hot and cold streaks aside);
  - **Best teams**: the top ten by team rating;
  - **Fastest skaters**, **Hardest shots**, **Sharpest shooters**, **Best passers**, **Best
    stickhandlers**, **Biggest hitters**: the top ten by that rating (speed, shot power, shot
    accuracy, pass accuracy, stick handling, checking), shown as the roster screen shows it. The
    game rates each of these 0 to 6 and plays a rating as five times it, at most 30, a hot or cold
    streak added (so a 7 or more plays as a 6, but for a streak); the roster screen shows 0 to 6 as
    25, 34, 43, 54, 72, 90 and 99, with nothing between, and its reckoning runs over past 7 (8 to
    14 come out as 25). So rosters that rate past 7 (as NHL 94 2025 does, for its own code)
    show their own numbers there instead, and say so;
  - **Heaviest skaters**, **Lightest skaters**: ten of each, in pounds as the roster screen has them;
  - **Power play**, **Penalty killing**, **Home ice**, **On the road**: the teams by the bonus
    their skaters' ratings gain a man up or at home (`pp`, `home`), or lose a man down or away
    (`pk`, `away`), those as good on one line;
  - **The rosters in numbers**: their players, forwards and defensemen, how many shoot left and
    right, the average skater's weight, the number worn most, the rosters' sizes (the biggest and
    smallest, or how many teams share them), and the teams that score most and allow least when
    the playoffs simulate their other games (`offense`, `defense`).

The cartridge's own figures appear once its ROM is chosen.

## When something is wrong

`--check-rosters DIR` builds the rosters and says what holds, or what is wrong and where, with the
file and line: `players.csv, line 14: shot_power: 16 is not from 0 to 15`, `goalies.csv: ANA has 1
goalies: 2 to 4`, `.../art/logos/BOS.png: the colour #E02000 at 12, 30 is none of its palette's (the
PNG as written has them)`. Rosters that will not
read are left off the Rosters page's list, and the terminal says why. `--rosters DIR` with
`--headless` plays one without the window, which is how the tests play them.
