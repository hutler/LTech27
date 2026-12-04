#pragma once
#include "room_save.h"
#include "server.hpp"

namespace room {
struct WalkInput {
    float forward = 0, right = 0;
    float yaw = 0, pitch = 0;
};

struct PickupBinding {
    pickup::EntityId id;
    Placement placement;
};

// One local session. The renderer and the headless host use the same command handler.
class RoomHost {
public:
    explicit RoomHost(const RoomMap& map, const RoomSave* saved = nullptr);
    void step(WalkInput input);
    pickup::EntityId focus() const;
    bool doorInReach() const;
    bool openDoor(pickup::ConnectionId peer);
    unsigned doorStep() const { return doorStep_; }
    bool doorActivated() const { return doorActivated_; }
    RoomSave captureSave();
    pickup::OpenConnection join();
    pickup::Dispatch use(pickup::ConnectionId peer, pickup::PickupRequest request);
    pickup::WorldView snapshot() const { return world_.view(); }
    const auto& pickups() const { return pickups_; }
    DirectX::XMFLOAT3 eye() const { return eye_; }
    DirectX::XMFLOAT3 aim() const { return aim_; }
    unsigned ticks() const { return physics_.ticks(); }
    Pose pose() { return physics_.pose(); }
    bool rayHitsDoor(float x) const { return physics_.rayHitsDoor(x); }

private:
    PhysicsRoom physics_;
    pickup::World world_;
    pickup::Server server_;
    std::vector<PickupBinding> pickups_;
    std::string doorGuid_, boxGuid_;
    unsigned doorStep_ = 0;
    bool doorActivated_ = false;
    DirectX::XMFLOAT3 eye_, aim_{};
};
}
