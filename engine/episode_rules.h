#pragma once
#include "arena/script_rules.h"

namespace episode {
enum class MoverUse { Ignore, Open, OpenLinked, Close, GoldKey, SilverKey, StartTrain };
enum class TriggerUse { Ignore, Fire, ConsumeAndFire, Teleport, ChangeLevel };
enum class Reward { None, Consume, Key, Rune, Health, Armor, Suit, Power, Ammo };
enum class TouchKind { None, Pickup, Mover, Trigger };
enum class TouchAction { Ignore, Use, PostponeClose, Push, Hurt };
struct MapRules {
    script::Function<int, const char*, bool, bool, float> spawnTouch{"spawn_touch"};
    script::Function<script::Float2, const char*, int, bool, int, bool, int, float, float> brushTouch{"brush_touch"};
    script::Function<int, const char*> species{"monster_species"};
    script::Function<script::Int4, const char*, arena::Vec> pickup{"pickup_touch"};
    script::Function<int, const char*, int, int, int, bool, bool> moverUse{"mover_use"};
    script::Function<bool,const char*> isMover{"is_mover"};
    script::Function<script::Float4, const char*,arena::Vec, arena::Vec, float> move{"mover_step"};
    script::Function<int, const char*, int, bool, bool, float> wait{"mover_wait"};
    script::Function<script::Int3, const char*, int, int, int, float> trigger{"trigger_use"};
    script::Function<bool, const char*, int, bool, float> directUse{"direct_use"};
    script::Function<script::Float3, int, float, float, bool, bool, int> liquid{"liquid_tick"};
    script::Function<std::string, const char*> model{"registered_model"};
    script::Function<int, const char*, const char*> registeredSpawn{"registered_spawn"};
    script::Function<script::Int4, const char*, int, arena::Vec> registeredTouch{"registered_touch"};
    script::Function<int> placementCount{"placement_count"};
    script::Function<std::string, int> placementLevel{"placement_level"}, placementKey{"placement_key"},
                                       placementClass{"placement_class"};
    script::Function<arena::Vec, int> placementOrigin{"placement_origin"};
    script::Module module{script::gameDirectory() / "objects.das",
        {&spawnTouch,&brushTouch,&species,&pickup,&moverUse,&isMover,&move,&wait,&trigger,&directUse,&liquid,&model,&registeredSpawn,&registeredTouch,
         &placementCount,&placementLevel,&placementKey,&placementClass,&placementOrigin}, "Map", "classes",true};
};
}

