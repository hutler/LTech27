#pragma once
#include "room_physics.h"
#include <optional>

namespace room {
class Patrol {
public:
    Patrol(PhysicsRoom& physics, const RoomMap& map, const Placement& spawn, const PatrolView* saved);
    void steer(PhysicsRoom& physics);
    void sample(PhysicsRoom& physics) { state.feet = physics.characterFeet(body); }
    PatrolView state;
    wi::ecs::Entity body;
private:
    std::array<Placement,2> points_;
    size_t target_ = 0;
};
}
