# PC pictures and the layer order

The PC options (`--pc-sprites`, `--pc-ref`, `--pc-logos`, `--pc-anthems`) draw NHL 95 PC's pictures over the cartridge's finished
picture (`native/pcspr.c`, `pcspr_present`). The game is not changed. This page says where each picture goes in depth,
so it is always above what it should be above and below what it should be below.

## The cartridge (NHL 94, Genesis VDP)

The VDP composes each pixel from these layers, back to front:

| # | Layer | What NHL 94 puts there |
|---|---|---|
| 1 | backdrop colour | black around the picture |
| 2 | plane B, low priority | the rink: ice, lines, circles, the centre ice crest |
| 3 | plane A, low priority | little in play |
| 4 | sprites, low priority | skaters, goalies, nets, puck and its shadow, the player arrows and markers. In the link order, the first entry is on top. `SprSort` / `setsortcords` write the 16 objects in `OOlist` order, so nearer objects come first |
| 5 | plane B, high priority | the near boards |
| 6 | plane A, high priority (and the window plane in its area) | the face-off and penalty windows (`fo_window`, `dobitmap` with `printa`'s priority bit), the PK/PP and "Period Over" banners, the clock and score boxes |
| 7 | sprites, high priority | the sprites whose attribute has bit 15 set |

The VDP also has line limits: 20 sprites and 320 pixels a line in H40, and a sprite at X 0 hides the rest of its line.

## The PC (NHL 95 PC, `Gameloop` / `DrawRinkOverlays`)

The PC draws each frame in this order: the rink zones, which carry the centre ice logo and its line. Then the penalty box markers,
`DrawRinkObjects`, the player markers and the puck. Then the 17 objects in `OOlist` order (far to near), with their jersey numbers.
Then the end boards art, the text overlay (`DrawTextOverlay`: the anthem's flag box and the face-off box), the call banner, and the
mouse pointer. The HUD panel is a separate strip.

## The combined model

Each PC picture takes the place of the cartridge picture it stands for:

| PC picture | Its place | So it is |
|---|---|---|
| centre ice logo and red line | plane B, the crest's cells | under every sprite, every high-priority tile, every window and box |
| skater, goalie, net | its own sprite's place in the link order, at that sprite's priority bit | behind the sprites before it (nearer objects, markers, arrows) and behind high tiles when it is low priority, but never cut to the cartridge sprite's shape |
| referee (`--pc-ref`) | a low-priority sprite, put in the link order by depth among the PC's skaters (in front of those farther up the screen, behind the nearer ones) | behind the windows, banners and boxes, and in depth order with the players |
| anthem flag box | over everything, like the PC's text overlay | on top |

How it is done: `layer_mask` copies the VDP and takes out the cartridge sprites that the PC pictures replace. It puts solid
pieces covering the PC picture's whole box into the copied sprite table at that place and priority, using tiles nothing else
uses (`free_tiles`). It then draws the lines twice, with the pieces in two colours. Where the two drawings differ, the piece shows,
so the PC picture shows there. The VDP itself decides what is in front, so every rule above, the window plane and the line limits
included, comes out the same as for the cartridge's own sprites. The cartridge sprite's leftover pixels are still given back their
background from a drawing without them.

The PC pictures are drawn back to front: the logo, then the skaters from the last listed to the first, with the referee at his
depth, then the flag box. The PC pictures in front of one another are layered by that drawing order, not by the masks.

## Fades

Colour RAM fades one component at a time (`cramfade`: a step of 2 to red, green and blue in turn, toward `palfadenew`). The PC
pictures get the same treatment, per component:

- Toward black, each component is lowered by the most that any colour has come down since the last steady palette.
- Up from black, each component is capped at the brightest that any colour has reached.

`forceblack` leaves colour RAM black with no fade running, and `palfadenew` still holds the colours to come back to. That counts
as black too. Nothing is drawn while the display is off or every colour is black. Before, the PC pictures flashed for one frame at
full brightness on the black screen before the penalty screen.

## Mirrored frames

The cartridge mirrors a skater's frame for half the directions, and the PC draws the same frames mirrored (`DrawFrameSprite`'s
flip). The jersey crest is drawn with colour numbers C0h-C4h, D0h-D4h, E0h-E4h and F0h-F4h. Each number is one column of the
crest, and the team's remap colours it. NHL 95 PC's `DrawSprite` (1CD73) swaps remap entries 0 and 4, and 1 and 3, of those four
groups while it draws a mirrored sprite, so the crest reads the right way round. `crest_flip` in pcspr.c does the same.

## NHL 95 PC's overlays (`native/pcled.c`)

The Game page rows **Message board**, **Clock and score** and **Pop-up text** draw NHL 95 PC's LED board (DrawTextOverlay 665AD), its
scoreboard (DrawHudPanel, DrawPanelClock, DrawPanelScore, DrawEnergyBar) and its call banners (DrawCallBanner 66FE2) last, over every other
layer, as the PC's DrawRinkOverlays (5CE12) draws them over its rink. The cartridge's boxes they replace (Framer boxes on plane A: the clock
9x5 and score 8x5 at row 23, the goal box 13h wide at row 2, the injury box 12h x 5 at row 3, the penalty shot box 1Bh x 8, the referee
window's text box 3 high at row 10) are taken out first (`pcled_hide`: the VDP drawn again with their map entries blank, 7FFh), so the
sprites, white ice and the fade see the picture without them.

**Clock and score: LED** is not the PC's: it is a design of this port's (asked for by the repository's owner), the cartridge's own clock box and
score box, where and as big as they are (Framer's 9 x 5 and 8 x 5 cells) and with what they show (printscores1: PerLabels' period label, its
small font's ST, ND and RD spelt out, then showclock's clock, the shootout's in a penalty shot or shootout, its minutes' tens left out when 0;
the EASN logo under them, which the cartridge leaves out in a power play; printscores1_ps: the away team's abbreviation and score on the score
box's second row, the home team's on its fourth), drawn as DrawTextOverlay draws the LED board: a 4 pixel black frame, the face filled 10h and
dotted in 9 (DitherRect), the text in SCOR3B's unlit dots (25h) under SCOR2B's lit (27h). The logo is the cartridge's own picture of the box (each
pixel of its rows 2 and 3 that is not black): its fill (the most common colour that is not a grey: the EA's orange) lit 27h, the rest of it
(its outline and stripes) 25h. With no logo the line is in the middle of the box.

**LED green** and **LED colour** draw the same logo pixels as LEDs instead: every other pixel (a checkerboard) is a lit dot, in three
tones by what the pixel is in the logo, its fill brightest, the bevel round it middle and the stripes dimmest (green, or orange and dark red),
the brighter two with a glow on the dots between them. **LED short** leaves the logo out and draws each box only as high as DrawCallBanner's
banners (9 + 8 = 17 pixels: the line of text and its frame), centred across the cartridge's box and at its bottom.

**Score box** (shown with any LED style): **Two-line** is the cartridge's score box as above; **One-line** draws it as one short box,
"AWY 1 HOM 2", the away team then the home team, at the box's right edge and bottom.

**Score box: NHL 92** (with any Clock and score but NHL 95 PC, whose scoreboard has the scores; it needs no PC files) is not the
PC's either: the cartridge's own score box, where it is and in its own frame, laid out as NHL 92's (penalty.asm printscores1: the box
8 x 5 at column 24, row 23, DoSmallLogo's 2 x 2 cell logos at columns 25 and 29 of rows 24-25, the scores under them). Its inside is
cleared to its own colour, the away team's crest drawn in columns 1-2 and the home team's in 5-6 of rows 1-2, and each score moved
under its crest, in the cartridge's own big digits (the score's two cells from rows 1 and 3). The crests are NHL 92's look, not its
art: each team's logo as the game has it (the roster set's or the cartridge's, `crest.c`: the logo box behind it taken out), or, when
the team wears an alternate jersey picked on the select-sides screen and the roster set has its crest (`art/logos/ABBR_alt1.png` ...),
that crest; shrunk to 16 x 16 in full colour, not the Genesis's: fitted by its outline, an area average in linear light of its alpha
premultiplied over the box's black, a light rim (0.75 pixel) where its edge is too dark to see on black, then a light unsharp mask.

The PC's routines run on the cartridge's events, read once a game frame from its RAM (setvideo's sprite pass): PostGoalEvent at the
referee's goal call (RefPen 0Eh, with a new ScoreSum entry), PostPenaltyEvent at a new PenSum entry (InProgress), the penalty shot when the
penalty shot box opens (gmode2 bit 7), PostInjuryEvent when the injury box opens (InjCntDown 1 to 0), AddPenalty2's banners at each new PenBuf
entry, CrowdOnStoppage and assrefwhistle's close at the whistle (gmclock set), assrefgoalpa's close once the goal board is fully shown,
chkprogress's banner clear when play stops for the penalty (sfhor), PenGoalStuff's at a goal, and puckfaceoff2's reset when the puck goes to
the face off (pfaceoff2, behind the cartridge's fade to black). UpdateTextOverlay steps while play is stopped (gmode bit 0), as the PC's
chkprogress calls it. Their random numbers are pcled.c's own.

Where it is not the PC's:
- The screen: 224 lines with no 32 line panel strip above the rink. The board keeps the PC's view coordinates from the top left of the rink
  view (0Ch, 0Ch). The banner does not: at the PC's 0Ch, 95h it would be far from the referee, so it is where the cartridge puts the text it
  replaces (penalty94.asm prefmes): on the vertical rink framed under the referee's window (RefsMap on plane A at 2, 2, 7 x 8 cells; the text
  at column 5 less half its length, row 10, in a frame 3 rows high), its middle the middle of the cartridge's frame (x 44 in 4:3 and 16:9
  alike, the frame at 11-76, 83-100), its text on the cartridge's text row (y 88); on the penalty screen on the cartridge's line, row 11,
  centred on column 17 (str_prefmes_3); in 4:3 the Genesis' 256 column pixel is wider than the PC's. The scoreboard is three parts of the PC's 320 x 32 panel, drawn where
  the cartridge's boxes are: the clock and PERIOD part (131-187) at the clock box, the home part (0-69: crest, score, LINE, energy) and the
  away part (250-319) side by side, right-aligned at the score box; the panel's penalty lists and line group bars (70-130, 188-249) are not
  drawn. In 4:3 the two score parts reach over the rink's bottom middle.
- The PC waits for its board: assrefgoalpa holds the referee while the goal board runs, InProgress and puckfaceoff2 hold the face off until it
  is gone. The cartridge does not wait, so the board closes when the puck goes to the face off (pfaceoff) and is cleared at its set-up.
- The timers count the cartridge's game frames (60 a second, Vcount), not the PC's drawn frames.
- The crowd meter of the FANOM picture and CrowdOnStoppage's 700 test read the PC Crowdlevel of the cartridge's crowd (pcsfx.c's mapping);
  UpdateTextOverlay's boost of Crowdlevel is the PC's sound, not modelled. CrowdOnStoppage's samples are not played (the board's place they
  take is kept); speech, music and a sound card are taken as on.
- Not in the cartridge, so not shown: SAVED (sequence 8, the PC's goalie notes), the PULL / RETURN GOALIE banners (the PC's goalie menu),
  2 LINE PASS and the delayed offside (checkob), "served by #" (a teammate serving a goalie's penalty), energywarn's red bars.
- A goal's "(n)" counts the scorer's goals in this game (the cartridge keeps no season totals); shown outside exhibition games as on the PC.
- A penalty the PC has no name for (its "" entry, or the mods' penalties) shows the cartridge's name.
- The cartridge's "Period Over" / "Game Over" and other referee window texts go with the Pop-up text row; the PC has no banner for them.
- The horizontal penalty screen's own text line (row 0Bh) stays; the face off window, the referee window, the three stars and the shootout
  boxes stay the cartridge's.
- Nothing is drawn in the instant replay or the pause, and with a 16:9 player's wide rink seen in 4:3 (wide_crop) only the parts over the
  cartridge's plane A boxes follow the crop.
