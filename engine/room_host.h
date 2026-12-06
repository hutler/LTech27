#pragma once
#include "room_save.h"
#include "server.hpp"
#include "arena_host.h"
#include "room_script.h"
#include "room_stream.h"
#include "gameplay_world.h"

namespace room {
struct PickupBinding {
    pickup::EntityId id;
    Placement placement;
};

// The local session uses player 1. LAN peers share the same world and fixed step.
class RoomHost {
public:
    explicit RoomHost(const RoomMap& map, const RoomSave* saved = nullptr, std::filesystem::path script = {}, std::filesystem::path gameplayLayout = {});
    void step(WalkInput input);
    void setInput(pickup::PlayerId player, WalkInput input);
    void stopInput(pickup::PlayerId player);
    void simulate();
    pickup::EntityId focus(pickup::PlayerId player = 1) const;
    bool doorInReach(pickup::PlayerId player = 1) const;
    bool openDoor(pickup::ConnectionId peer);
    float doorStep() const { return doorStep_; }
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
    bool hasGameplay() const { return bool(gameplay_); }
    gameplay::Frame gameplayFrame(pickup::PlayerId player) const {
        auto frame=gameplay_->view(int(player)); frame.focus=gameplay_->focus(eye(player),aim(player)); return frame;
    }
    bool useGameplay(pickup::PlayerId player,const std::string& guid) {
        return gameplay_ && gameplay_->use(int(player),guid,eye(player),aim(player));
    }
    bool isArena() const { return arena_.has_value(); }
    arena::Frame arenaFrame(pickup::PlayerId player=1) const { return arena_->view(int(player)); }
    DirectX::XMFLOAT3 eye(pickup::PlayerId p = 1) const { return walkers_.at(p).eye; }
    DirectX::XMFLOAT3 aim(pickup::PlayerId p = 1) const { return walkers_.at(p).aim; }
    unsigned ticks() const { return physics_.ticks(); }
    Pose pose() { return physics_.pose(); }
    bool rayHitsDoor(float x) const { return physics_.rayHitsDoor(x); }
    void streamWorld(const std::filesystem::path& manifest) { stream_=std::make_unique<RoomStream>(physics_,manifest); }
    const RoomStream* stream() const { return stream_.get(); }

private:
    PhysicsRoom physics_;
    std::unique_ptr<RoomStream> stream_;
    RoomScript rules_;
    pickup::World world_;
    pickup::Server server_;
    std::vector<PickupBinding> pickups_;
    std::optional<Patrol> patrol_;
    std::optional<ArenaHost> arena_;
    std::optional<gameplay::World> gameplay_;
    std::string doorGuid_, boxGuid_;
    float doorStep_ = 0;
    bool doorActivated_ = false;
    struct Walker {
        wi::ecs::Entity entity;
        DirectX::XMFLOAT3 eye, aim;
        WalkInput input;
        unsigned lastJump=0, lastFirePress=0;
    };
    Placement spawn_;
    std::map<pickup::PlayerId, Walker> walkers_;
    void addPlayer(pickup::PlayerId player);
};
}
