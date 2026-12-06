#include "world.h"
#include "script_rules.h"

namespace arena {
Vec PlayerController::velocity(Vec v, Vec wish, bool ground, bool jump) {
    return combatRules().movement(v, wish, ground, jump);
}
}
