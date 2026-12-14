/* Game rules (rules.h): Classic until the platform sets them at power on. */
#include <string.h>
#include "game.h"
#include "rules.h"

const uint8_t rule_classic[RULE_COUNT] = RULES_CLASSIC;
uint8_t rules[RULE_COUNT] = RULES_CLASSIC;

