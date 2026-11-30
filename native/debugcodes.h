/* The Game page's debug aids (debugcodes.c): codes typed during a game, a short period length; offline only */
#pragma once
enum { DC_HOMEGOAL, DC_AWAYGOAL, DC_PSHOT, DC_PENALTY, DC_INJURY };
void debugcodes_init(int (*offline)(void));   /* offline: 1 when not in a session or online play */
void debugcodes_arm(int code);                /* a code typed: it happens at the next frame it can */
void debugcodes_period(int v);                /* 1: the setup menu's Per. Length offers 30 Seconds and 5 Seconds */
