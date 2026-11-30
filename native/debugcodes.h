/* The Game page's debug aids (debugcodes.c): codes typed during a game, a short period length; offline only */
#pragma once
enum { DC_HOMEGOAL, DC_AWAYGOAL, DC_PSHOT, DC_PENALTY, DC_INJURY };
void debugcodes_init(int (*offline)(void));   /* offline: 1 when not in a session or online play */
void debugcodes_arm(int code);                /* a code typed: it happens at the next frame it can */
void debugcodes_period(int v);                /* 0 the game's period length, 1 5 seconds, 2 30 seconds */
