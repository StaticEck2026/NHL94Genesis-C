# PC sprite gaps: the last cartridge frames in NHL 95 PC's colours

For the Game page's "PC sprites" mode (`native/pcspr.c`): pictures in 95 PC sprite indices (team zones 144-191, crest 192+, fixed 0-143, 255 clear) for the frames that mode still drew from the cartridge or from a 95 PC frame in another pose. Same pose and pixel footprint as the cartridge frame. Made in EA-NHL-Tools `NHL-exclusive-sprites-PC-colors/pc_sprite_gaps/` (code, checks, contact sheets), the same final3l pipeline as `X94G.PPV`.

Both files are in the retail 95 PC picture format (SHPI + SPIT RLE, read by `shape()` / `xbank()` in `native/pcspr.c`):

| file | pictures | tag | origin (`xoff,yoff`) |
|---|---|---|---|
| `XGAP.PPV` | 53 | the cartridge's frame number (1-based): goalie ready 539-562; goalie 658, 660, 661, 662, 668, 672, 674, 675, 676, 679, 685, 699, 702, 703, 704, 709; skater 381, 382, 383, 746, 754, 755, 756, 771, 772, 773, 777, 785, 802 | the cartridge frame's origin inside the picture, as in `X94G.PPV` |
| `XBOX.PPV` | 6 | the crowd frame (Crowd.anim / CrowdFrameList, 0-based as `box_man()` reads it) in decimal: 0026-0028 = 1Ah-1Ch (side view, 16x32), 0057-0059 = 39h-3Bh (front view, 16x24) | bottom centre (w/2, h) |

- The home men 1Dh-1Fh and 3Ch-3Eh are the same drawings as 1Ah-1Ch and 39h-3Bh: use the same picture with the home team's colours (1Ah-1Ch / 39h-3Bh are the away team's).
- Reused, not redrawn: 757 and 789 = 773; 745 = 777; 753 = 785; 786 / 787 = 754 / 755 mirrored; 788 = 756; 816 = 802 mirrored; NHLPA 93's 381-383 and 94 SNES's 365-367 = 381-383. 716-736 are unused.
- Crest: the front-view box men (0057-0059, for 39h-3Eh) carry the full 5x4 chest crest (192-196 / 208-212 / 224-228 / 240-244, rows 11-14, cols 5-9), as NHL 95 PC's front-facing skaters do; draw them through the crest remap like any PC skater (and `crest_flip()` when mirrored). The side-view men (0026-0028) have none, like the PC's seated man 382, and the goalies none, like the PC's goalies.
- `banks_index.csv`: per picture, size, origin and the 95 PC frame whose header bytes were copied.
