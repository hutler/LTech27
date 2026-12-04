#pragma once
#include "room_save.h"
#include "server.hpp"
#include "arena_host.h"

namespace room {
struct PickupBinding {
    pickup::EntityId id;
    Placement placement;
};

// The local session uses player 1. LAN peers share the same world and fixed step.
class RoomHost {
public:
    explicit RoomHost(const RoomMap& map, const RoomSave* saved = nullptr);
    void step(WalkInput input);
    void setInput(pickup::PlayerId player, WalkInput input);
    void stopInput(pickup::PlayerId player);
    void simulate();
    pickup::EntityId focus(pickup::PlayerId player = 1) const;
    bool doorInReach(pickup::PlayerId player = 1) const;
    bool openDoor(pickup::ConnectionId peer);
    unsigned doorStep() const { return doorStep_; }
    bool doorActivated() const { return doorActivated_; }
    RoomSave captureSave();
    pickup::OpenConnection join(pickup::PlayerId player = 1);
    void disconnect(pickup::ConnectionId peer) { server_.disconnect(peer); }
    void suspendPlayer(pickup::PlayerId player);
    void removePlayer(pickup::PlayerId player);
    const auto& inventory(pickup::PlayerId player) const { return world_.inventory(player); }
    pickup::Dispatch use(pickup::ConnectionId peer, pickup::PickupRequest request);
    pickup::WorldView snapshot() const { return world_.view(); }
    const auto& pickups() const { return pickups_; }
    const PatrolView* patrol() const { return patrol_ ? &patrol_->state : nullptr; }
    bool isArena() const { return arena_.has_value(); }
    arena::Frame arenaFrame(pickup::PlayerId player=1) const { return arena_->view(int(player)); }
    DirectX::XMFLOAT3 eye(pickup::PlayerId p = 1) const { return walkers_.at(p).eye; }
    DirectX::XMFLOAT3 aim(pickup::PlayerId p = 1) const { return walkers_.at(p).aim; }
    unsigned ticks() const { return physics_.ticks(); }
    Pose pose() { return physics_.pose(); }
    bool rayHitsDoor(float x) const { return physics_.rayHitsDoor(x); }

private:
    PhysicsRoom physics_;
    pickup::World world_;
    pickup::Server server_;
    std::vector<PickupBinding> pickups_;
    std::optional<Patrol> patrol_;
    std::optional<ArenaHost> arena_;
    std::string doorGuid_, boxGuid_;
    unsigned doorStep_ = 0;
    bool doorActivated_ = false;
    struct Walker {
        wi::ecs::Entity entity;
        DirectX::XMFLOAT3 eye, aim;
        WalkInput input;
        unsigned lastJump=0;
    };
    Placement spawn_;
    std::map<pickup::PlayerId, Walker> walkers_;
    void addPlayer(pickup::PlayerId player);
};
}
