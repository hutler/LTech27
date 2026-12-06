#pragma once
#include "game_script.h"
#include "protocol.h"

namespace script {
template<> struct Type<arena::Vec> { static constexpr auto id = DAS_TYPE_FLOAT3; };
}
namespace arena {
struct CombatRules {
    script::Function<int, const char*> species{"species_id"};
    script::Function<Vec, Vec, Vec, bool, bool> movement{"player_velocity"};
    script::Function<script::Int2, int> gun{"gun_profile"};
    script::Function<script::Int3, int, int, unsigned, unsigned, int> fire{"weapon_fire"};
    script::Function<Vec, Vec, int> pellet{"pellet_direction"};
    script::Function<Vec, int, Vec> launch{"launch_velocity"};
    script::Function<int, int> lifetime{"projectile_lifetime"};
    script::Function<Vec, int, Vec> integrate{"projectile_velocity"};
    script::Function<Vec, Vec, Vec> bounce{"grenade_bounce"};
    script::Function<int, int, bool, bool, int> contact{"projectile_contact"};
    script::Function<script::Float3, int> hit{"weapon_hit"};
    script::Function<script::Float3, float> splash{"blast_falloff"};
    script::Function<script::Int3> life{"player_life"};
    script::Function<script::Int2, int, int, int, int> supply{"player_supply"};
    script::Function<int, int, int, int, bool> amount{"damage_amount"};
    script::Function<script::Int2, int, int, int> damage{"player_damage"};
    script::Function<script::Int4, int> vitals{"enemy_vitals"};
    script::Function<script::Float4, int> body{"enemy_body"};
    script::Function<script::Float3, int> attackProfile{"enemy_attack_profile"};
    script::Function<script::Int4, int, float, float, int, int, int, int, int, int> think{"enemy_think"};
    script::Function<script::Int4, int, float> attack{"enemy_attack"};
    script::Module module{script::gameDirectory() / "combat.das",
        {&species,&movement,&gun,&fire,&pellet,&launch,&lifetime,&integrate,&bounce,&contact,&hit,&splash,
         &life,&supply,&amount,&damage,&vitals,&body,&attackProfile,&think,&attack}, "Combat","classes",true};
};
CombatRules& combatRules();
}

