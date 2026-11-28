# Modern roster sets (2025-26 and current)

Scripts that make three roster folders for the game from the NHL's own data:

| Set | Folder | Teams and players | Stats behind the ratings |
| --- | --- | --- | --- |
| 2025-26 Opening Night | `sets/opening` | each team's dressed players in its first 3 games of 2025-26 | 2024-25 (early 2025-26 for players new to the league) |
| 2025-26 Trade Deadline | `sets/deadline` | the first 3 games on or after March 7, 2026 | 2025-26 to the deadline |
| Current | `sets/current` | the last 3 games before the day it is run | the last 12 months |

32 teams each, no All-Star teams. The folders are the game's roster format (docs/ROSTERS.md): copy one into `rosters/`
beside the game and choose it on the Rosters page, the Game page's Rosters row, or the setup menu's Rosters line.

**Nothing here is the NHL's art.** The logos, photos and jersey colours the scripts make are the NHL's and
nhluniforms.com's: they stay in your work folder (`ROSTERS_MODERN_WORK`, default `out/rosters-modern`), never in a
public repository.

## Steps

Run them in this order from the repository's folder. Each one caches what it downloads, so a run that stops can start again.

1. `fetch.py`: the schedules and box scores; writes `dressed.json` (who dressed for each team in each set's games).
2. `stats.py`: the NHL stats reports (summary, real time, time on ice, penalties, percentages, per game; goalies'
   summary and advanced) for each set's window; writes `stats.json`.
3. `edge.py`: NHL EDGE skating speed, bursts over 20 mph and hardest shot; writes `edge.json`.
4. `logos.py`: each team's logo from nhl.com's SVG, cut to 48 x 48 in at most 15 Genesis colours.
5. `jerseys.py`: each team's home, away and alternate jerseys (body, stripes, pants) from nhluniforms.com's pages.
6. `photos.py`: each player's head shot of that season and team (a goalie: his NHL action shot cropped to his masked
   head, when it shows him with that team), on the cards' dark background, as the game's 8-grey photo
   (`art/photos/P<id>.png`) and its colour face (`art/photos/colour/P<id>.png`). Needs mediapipe and its pose
   model at `ph/pose.task` in the work folder.
7. `build.py`: the folders: teams, players, goalies, lines, pictures, colours (`uniforms.py`), logos.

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
has `home` (the dark jersey, as teams wear now), `away` (the white) and `alt1` ... `alt3`, which the select-sides
screen offers when the Game page's **Alternate jerseys** is on.
