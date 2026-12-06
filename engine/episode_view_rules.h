#pragma once
#include "game_script.h"
namespace episode {
struct ViewRules {
    script::Function<script::Float4, int> weapon{"weapon_view"};
    script::Function<script::Float3, float, float, float, bool> bob{"weapon_bob"};
    script::Function<script::Float3, int> flash{"weapon_flash"};
    script::Function<std::string, int, int, int, int, int, bool> hud{"hud_text"};
    script::Function<bool, int, bool, bool> crosshair{"show_crosshair"};
    script::Module module{script::gameDirectory() / "view.das", {&weapon,&bob,&flash,&hud,&crosshair}, "View","classes",true};
    unsigned lastPoll = 0;
};
inline ViewRules& viewRules() { static thread_local ViewRules rules; return rules; }
}

