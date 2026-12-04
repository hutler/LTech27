#pragma once
#include "room_physics.h"
#include <optional>

namespace room {
enum class PatrolMode { Walking, WaitingForDoor };
struct PatrolView {
    std::string guid, target;
    DirectX::XMFLOAT3 feet{};
    float yaw = 0;
    PatrolMode mode = PatrolMode::Walking;
};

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
