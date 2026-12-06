#pragma once
#include "world_document.h"
#include "../game_script.h"

class SubmapScript {
public:
    explicit SubmapScript(const std::string& path);
    bool tick(WorldDocument& world);
private:
    script::Function<bool> update_{"world_tick"};
    script::Module module_;
};

