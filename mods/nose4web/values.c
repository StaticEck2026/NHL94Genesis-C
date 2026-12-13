/* The NOSE4Web number rules' values (rules.h N4W(); the ROM's mods/nose4web/values.js): each choice's number. Moved here
 * from src/rules.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the NOSE4Web number rules' numbers, choice 1 on (choice 0: the cartridge's, at the place that reads it) */
int n4w_number(int rule, int choice)
{
    static const int16_t n[RULE_N4W_LAST - RULE_N4W_GOALIE_HOLD + 1][4] = {
        [RULE_N4W_GOALIE_HOLD - RULE_N4W_GOALIE_HOLD] = { 90, 180, 300 },
        [RULE_N4W_GOALIE_DIVE - RULE_N4W_GOALIE_HOLD] = { 60, 120 },
        [RULE_N4W_GOALIE_WIDTH - RULE_N4W_GOALIE_HOLD] = { 24, 48 },
        [RULE_N4W_GOALIE_OUT - RULE_N4W_GOALIE_HOLD] = { 245, 215, 200 },
        [RULE_N4W_GOALIE_LINE - RULE_N4W_GOALIE_HOLD] = { 200, 140 },
        [RULE_N4W_DRAIN - RULE_N4W_GOALIE_HOLD] = { 24, 48, 16 },
        [RULE_N4W_RECOVERY - RULE_N4W_GOALIE_HOLD] = { 6, 14 },
        [RULE_N4W_BURST_COST - RULE_N4W_GOALIE_HOLD] = { 102, 0 },
        [RULE_N4W_BURST_PUSH - RULE_N4W_GOALIE_HOLD] = { 32 },
        [RULE_N4W_TURN - RULE_N4W_GOALIE_HOLD] = { 225, 100 },
        [RULE_N4W_PENALTY_SECONDS - RULE_N4W_GOALIE_HOLD] = { 45, 40, 30, 20 },
        [RULE_N4W_LINE_BOX - RULE_N4W_GOALIE_HOLD] = { 360, 480, 600 },
        [RULE_N4W_HOT_COLD - RULE_N4W_GOALIE_HOLD] = { 6, 3, 1 },
        [RULE_N4W_GOALIE_DELAY - RULE_N4W_GOALIE_HOLD] = { 8, 12, 24, 34 },
        [RULE_N4W_STAMINA - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_SKATE_DRAIN - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_PUCK_FRICTION - RULE_N4W_GOALIE_HOLD] = { 8, 10, 11 },
        [RULE_N4W_BASE_WEIGHT - RULE_N4W_GOALIE_HOLD] = { 150, 160, 170 },
        [RULE_N4W_REFEREES - RULE_N4W_GOALIE_HOLD] = { 26, 17, 9, 6 },
        [RULE_N4W_DELAYED_CALLS - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_SHOOTOUT_SC1 - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_HIT_ENERGY - RULE_N4W_GOALIE_HOLD] = { 204, 410, 1365 },
        [RULE_N4W_HOLD_ENERGY - RULE_N4W_GOALIE_HOLD] = { 102, 204, 682 },
        [RULE_N4W_INJURIES - RULE_N4W_GOALIE_HOLD] = { 1, 2, 3, 4 },
        [RULE_N4W_RESTED_LINES - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_CLUTCH - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_CHOPPY_ICE - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_REAL_TIME - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_INSTIGATOR - RULE_N4W_GOALIE_HOLD] = { 1, 2 },
        [RULE_N4W_FIGHT_LIMIT - RULE_N4W_GOALIE_HOLD] = { 1, 2, 3 },
        [RULE_N4W_FIGHT_INJURIES - RULE_N4W_GOALIE_HOLD] = { 1, 2, 3 },
        [RULE_N4W_FIGHT_SECONDS - RULE_N4W_GOALIE_HOLD] = { 180, 120, 60 },
        [RULE_N4W_FIGHTS_FOUR - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_FIGHT_MOMENTUM - RULE_N4W_GOALIE_HOLD] = { 1, 2 },
        [RULE_N4W_INJURY_NAMES - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_SHOOTOUT_INJ - RULE_N4W_GOALIE_HOLD] = { 1 },
        [RULE_N4W_OT_SKATERS - RULE_N4W_GOALIE_HOLD] = { 1, 2 },
        [RULE_N4W_OT_LENGTH - RULE_N4W_GOALIE_HOLD] = { 300, 180, 1200 },
    };
    return n[rule - RULE_N4W_GOALIE_HOLD][choice - 1];
}
