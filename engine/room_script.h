#pragma once
#include "world.hpp"
#include "game_script.h"

namespace room {
class RoomScript final : public pickup::PickupRule {
public:
    explicit RoomScript(std::filesystem::path file);
    void poll() { module_.poll(); }
    pickup::PickupDecision pickupUse(bool locked, float distanceSq, float reach, bool focused, int space) const override;
    bool doorUse(bool active, bool focused, unsigned batteries) const;
    float doorTick(bool active, float phase, float fullTravel) const;
private:
    script::Function<script::Int2, bool, float, float, bool, int> pickup_{"pickup_on_use"};
    script::Function<bool, bool, bool, unsigned> use_{"door_on_use"};
    script::Function<float, bool, float, float> tick_{"door_on_tick"};
    script::Module module_;
};
}
