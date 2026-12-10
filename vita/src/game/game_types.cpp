#include "game_types.h"
#include <stdarg.h>
#include <stdio.h>

namespace mdd {

GameplayRules g_rules;
bool game_error_flag = false;
static char s_error_msg[512];
static GameErrorHandler s_handler = 0;

void apply_rules_by_mine_type(MineType type) {
    g_rules.CaveInsRandomOccurance = type == MINE_CHALLENGING;
    g_rules.CanDigOnGrabhook = type != MINE_CHALLENGING;
    g_rules.HalfResourceValues = type == MINE_CHALLENGING;
    g_rules.FaintingRemoveResourcesRule = type == MINE_PEACEFUL ? GameplayRules::FAINT_NONE : GameplayRules::FAINT_ALL;
    g_rules.FallingRockPushExtra = type == MINE_PEACEFUL;
    g_rules.FallingRockWarningAnimation = type == MINE_PEACEFUL;
    g_rules.CaveInsNever = type == MINE_PEACEFUL;
    g_rules.CanJumpFromLadder = type == MINE_PEACEFUL;
}

void set_game_error_handler(GameErrorHandler h) { s_handler = h; }

void game_error(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_error_msg, sizeof s_error_msg, fmt, ap);
    va_end(ap);
    game_error_flag = true;
    if (s_handler) s_handler(s_error_msg);
}

const char* game_error_message() { return s_error_msg; }

} // namespace mdd
