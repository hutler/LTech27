#pragma once
#include "room_physics.h"
#include "arena/world.h"
namespace room {
// Bridge between server gameplay IDs and Wicked/Jolt bodies, owned by RoomHost.
class ArenaHost final : private arena::Space {
  public:
    ArenaHost(PhysicsRoom& physics, const RoomMap& map);
    void connect(int player, wi::ecs::Entity& body, DirectX::XMFLOAT3 spawnEye);
    void detach(int player);
    void forget(int player);
    void control(int player, const arena::Command&, DirectX::XMFLOAT3 aim, DirectX::XMFLOAT3 wish, bool jump);
    void step() { world_.step(*this); }
    arena::Frame view(int player) const { return world_.view(player); }
    bool alive(int player) const { return world_.alive(player); }

  private:
    PhysicsRoom& physics_;
    arena::World world_;
    std::map<int, wi::ecs::Entity*> players_;
    std::map<int, wi::ecs::Entity> enemies_;
    wi::ecs::Entity body(int id) const;
    arena::Hit trace(arena::Vec from, arena::Vec to) override;
    arena::Vec feet(int id) override;
    void moveEnemy(int id, arena::Vec direction, float speed) override;
    void place(int id, arena::Vec feet, arena::Species kind) override;
    void remove(int id) override;
};
} // namespace room
