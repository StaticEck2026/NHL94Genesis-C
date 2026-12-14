# Matchup pictures without colour flashes

On the scouting report's matchups, a new pair of pictures (the team logos to the first players, one pair to the next) shows in its own colours from its first frame.

- The NHL 94 Genesis ROM's mod: matchupsync.
- Game page row: Matchup pictures without colour flashes (RULE_MATCHUPSYNC), on in Recommended. Off is the cartridge's game: `make VANILLA=1` leaves this folder out (`native/vanilla/mods.c` stands in).

## Files

- `matchupsync.c`: RULE_MATCHUPSYNC: DrawMatchupPictures' colours copied to colour RAM at once (`matchupsync_now`, one-line hook in `src/scout.c`), not in the next vblank (palcount $64).
