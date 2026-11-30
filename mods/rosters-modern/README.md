# Modern roster sets (2025-26 and current)

Scripts that make four roster folders for the game from the NHL's own data:

| Set | Folder | Teams and players | Stats behind the ratings |
| --- | --- | --- | --- |
| 2025-26 Opening Night | `sets/opening` | each team's dressed players in its first 3 games of 2025-26 | 2024-25 (early 2025-26 for players new to the league) |
| 2025-26 Trade Deadline | `sets/deadline` | the first 3 games on or after March 7, 2026 | 2025-26 to the deadline |
| 2026-27 Opening Night | `sets/opening27` | each team's dressed players in its first 3 games of 2026-27 | 2025-26 (early 2026-27 for players new to the league) |
| 2026-27 Current | `sets/current` | the last 3 games before the day it is run | the last 12 months |

32 NHL teams each; the two 2026-27 sets also hold the 2027 All-Star teams (below). The folders are the game's roster format (docs/ROSTERS.md): copy one into `rosters/`
beside the game and choose it on the Rosters page, the Game page's Rosters row, or the setup menu's Rosters line.

The built sets are here, ready to use: `sets/opening`, `sets/deadline`, `sets/opening27` and `sets/current` (Abdul 2026-11-28: "Put
everything in the mod folder in the c port repo for now"). Opening and Deadline also hold the 12 Olympic men's teams
(below). The logos, photos and jersey colours in them are the NHL's and nhluniforms.com's, so this folder stays in
this private repository and is never copied to a public one. The game's vanilla code (`src/`) does not read any of it:
the folders are only used when a roster set is chosen.

## Steps

Run them in this order from the repository's folder. Each one caches what it downloads, so a run that stops can start again.

1. `fetch.py`: the schedules and box scores; writes `dressed.json` (who dressed for each team in each set's games).
2. `stats.py`: the NHL stats reports (summary, real time, time on ice, penalties, percentages, per game; goalies'
   summary and advanced) for each set's window; writes `stats.json`.
2b. `teamstats.py`: each set's team stats (the team ratings) as `teamstats.json`, and the standings (cities, nicknames,
   conferences) as `cur_stand.json`.
3. `edge.py`: NHL EDGE skating speed, bursts over 20 mph and hardest shot; writes `edge.json`.
4. `logos.py`: each team's logo from nhl.com's SVG: the game's own 16-colour logo (`<season>/`), and the same logo in
   full colour at the game's 48 x 48, clear round it: `rgba/` from the light SVG (the main menu, on white) and
   `dark/` from the dark SVG (the score box, on black); the Olympic flags too.
4b. `tfo.py`: thefaceoff.net's NHL centre ice archive, the reference for each team's centre ice: its list and the pictures
   of the sets' seasons (`tfo/`).
4c. `centre.py` (after `logos.py` and `tfo.py`; needs scipy): each team's centre ice as the team paints it that season, cut
   from the reference in layers: the logo with the faceoff circle's ring in its own colour (a disc reaching the ring, the logo's
   own white kept, a logo painted outside the circle kept there) `ice/rgba/<TEAM>.png` 116 x 94, the arena's lettering
   `ice/text/<TEAM>.png` (the Centre ice arena text option), the centre red line `ice/line/<TEAM>.png` 256 x 6 (the Centre red
   line option), and `ice/<TEAM>.png` (the game's own 48 x 32 centre ice in the cartridge's palette).
4d. `classic.py` (after `tfo.py`): the same for the cartridge's teams in 1992-93 and 1993-94, for the cartridge's, the Sega
   CD's and the built-in 1993-94 roster sets: `centre-ice/<season>/<ABBR>.png`, `text/`, `line/` (kept here in
   `centre-ice/`), which the game reads from `rosters/centre-ice/` next to it: copy the folder there.
5. `jerseys.py`: each team's home, away and alternate jerseys (body, stripes, pants) from nhluniforms.com's pages.
5b. `specials.py` (after `jerseys.py`): each team's special jerseys of the season (Stadium Series, Winter Classic,
   Heritage Classic, centennial and anniversary throwbacks, St. Pats ...), from the `<Team>Special<N>.png` pictures on
   the same pages, with their names for the select-sides screen: `uni/specials.json`.
6. `photos.py`: each player's head shot of that season and team (a goalie: his NHL action shot cropped to his masked
   head, when it shows him with that team), on the cards' dark background, as the game's 8-grey photo
   (`art/photos/P<id>.png`) and its colour face (`art/photos/colour/P<id>.png`). Needs mediapipe and its pose
   model at `ph/pose.task` in the work folder.
6b. `crests.py` (after `jerseys.py`): each alternate jersey's crest in full colour, for the score box, as `art/logos/dark/<TEAM>_alt1.png` ... (the `colours.csv` rows alt1-3):
   nhl.com's own SVG where it has one (CGY's, TBL's), else cut from nhluniforms.com's jersey picture. No file: the primary logo.
7. `dfo.py`: today's line combinations from DailyFaceoff, for the Current set; writes `dfo.json`.
8. `build.py`: the folders: teams, players, goalies, lines (`lines.py`), pictures, colours (`uniforms.py`; the setup banners' and matchup
   crest frames' two colours, each team's own, from `teamcolours.py`), logos, centre ice. `python3 teamcolours.py` puts
   those rows into the sets as they are.
8b. `pcjerseys.py <NHL95.iso or a folder with HOMEPALS.BIN, AWAYPALS.BIN and the .PPV banks> <set folder> <season>`:
   `pcjerseys.csv`, every `colours.csv` jersey for NHL 95 PC's sprites (see below).
9. `oly.py opening deadline`: adds the Olympic teams to those two sets (run it on a fresh `build.py` output).
   2026-27 Opening Night (`build.py opening27`) is the same season as Current, so it takes Current's jerseys, logos,
   centre ice and head shots from `sets/current` (then Deadline's and Opening's; the 25 players in none of them got
   theirs from `photos.py`); run it after Current. `stats.py`, `edge.py` and `teamstats.py` take window or set names to
   fetch only those.
10. `allstar.py <NHL95.iso> sets/opening27 sets/current`: adds the 2027 All-Star teams to the 2026-27 sets (again after a rebuild: it replaces its own).

## Where the lines come from

Current: DailyFaceoff's line combinations of the day the set was made (its four forward lines, three D pairs, two
power play and two penalty kill units, and its starting goalie). DailyFaceoff keeps no past lines, so Opening
Night and Trade Deadline take theirs from the NHL's shift charts of the set's games: the forwards who were on the
ice together most at 5 on 5 make a line, the same for the D pairs, and the five (four) most often on the ice
together on the power play (penalty kill) make a unit. `SC1`, `SC2` and `CHK` are the top three forward lines
with the three D pairs, `F4` the fourth line (for the Lines option's NHL 95 PC lines). A player the source names
who isn't on the set's roster (hurt, sent down) is replaced by the best one left.

## How the ratings are made

Each rating is a player's rank among all the league's players of his position, spread to the cartridge's own spread
of that rating (so a set has as many 6s as the cartridge does). Skaters: EDGE top speed and bursts (speed, agility),
hardest shot (shot power), even strength points per 60, shot attempts for and against while on the ice (offensive
and defensive awareness), takeaways and giveaways, hits, blocked shots, penalty kill and power play ice time,
shooting percentage, primary assists, fighting majors, height and weight. Goalies: save percentage (shrunk toward
the league's over 600 shots), quality starts, goals against, age; a goalie's starts share sets how often he starts.
Team ratings come from points percentage, goals for and against, power play and penalty kill.

## The jerseys

The cartridge's skater sprites take their jersey from 16 colours: 3 to 5 the pants, 8 and 9 the stripes, 10 the
second stripe, 11 to 13 the jersey (light, main, dark); skin, stick and gloves stay the art team's. `colours.csv`
has `home` (the dark jersey, as teams wear now), `away` (the white) and `alt1` ... `alt8`, which the select-sides
screen offers when the Game page's **Alternate jerseys** is on: first the alternates of nhluniforms.com's main picture,
then the season's special jerseys (`specials.py`), each under its own name (the `name` column).

NHL 95 PC's sprites (the Game page's **PC sprites**) paint the uniform with colour numbers 0x90 to 0xFF, each a part
in one shade, which a team's PC record colours. `pcjerseys.py` gives every jersey its own: the art team's record whose
jersey is as light, each number's part found on that record (0xB1 and 0xB4 the pants, 0xA5's colour family the body,
the other families, the most used first, the two stripes) and painted in the modern jersey's colour, as much lighter
or darker as the PC's shade is. Numbers coloured alike on every team (skin, skates) stay. The teams that wear the
1993-94 jerseys wear the PC's own records (its dark one home), Vancouver's black, yellow and red alternate too.

Abdul's fixes from his reviews of the jerseys (`jerseyfixes.txt`: a stripe, the helmet, the pants, a crest, a jersey that is
really the 1993-94 one) go over both: `uniforms.fixed` for `colours.csv`, `pcjerseys.fixes` for `pcjerseys.csv`.

Teams whose jerseys are the same as in 1993-94 (BOS BUF CGY CHI DET EDM LAK MTL NJD NYI NYR OTT PHI TOR) use the
cartridge's own palettes, the cartridge's dark jersey as home and its white as away (NYI with its waist stripes
flipped). Vancouver's black, yellow and red jersey is its first alternate.

## The 2027 All-Star teams

The 2027 All-Star Game (Feb 5-6 2027, UBS Arena) is five teams: Canada, the United States, Sweden, Finland and the World.
`allstar/rosters.csv` is NHL.com's projected rosters (July 2026, 9 skaters and 2 goalies each) until the real ones are
named after the December fan vote. The game needs 9 forwards and 6 defensemen, so `allstar.py` fills each team out with
its country's best other NHL players from the Olympic rosters (the World from the other Olympic countries), by their
ratings in the set. Logos: the flags, and a globe for the World (`allstar/svg/WLD.svg`). They come after the 32 NHL
teams, not for the cup.

## The Olympic teams (2026, Milano Cortina, men's)

`olympics/rosters.csv` is the 12 teams' rosters (Wikipedia's team rosters page) and `olympics/logos/` their flags,
in the logo colours the setup screen keeps (7 to 15). `oly.py` adds them after the 32 NHL teams, not for the cup. An
NHL player has his own ratings and photo; a player from another league gets an NHL player's ratings from the point
of the set's spread his league sits at (KHL above the AHL, Swiss and Swedish leagues, then Finland, Czechia and
Germany, then the rest), spread a little by name. They play the Game page's **Olympic tournament** (docs/ROSTERS.md).
