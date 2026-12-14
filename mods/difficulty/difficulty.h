/* The difficulty ladder's season parts (mods/difficulty/difficulty.c), called from the season mod's places in its code
 * (mods/season/season_hooks.c season_ext_at): a new season's step, the standings' Difficulty line. */
#pragma once
#include <stdint.h>

void df_season_at(uint32_t routine);                 /* (a season routine starts: season_gen.h SA_<name>) */
int df_pull_time(int seconds);                       /* (the cpu mod's goalie pull: the seconds left it pulls at, this step's) */
