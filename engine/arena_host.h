#pragma once
#include "room_physics.h"
#include "arena/world.h"
#include <functional>
namespace room {
// Bridge between server gameplay IDs and Wicked/Jolt bodies, owned by RoomHost.
class ArenaHost final : private arena::Space {
  public:
    ArenaHost(PhysicsRoom& physics, const RoomMap& map);
    ArenaHost(PhysicsRoom& physics,const std::vector<arena::Spawn>& spawns)
        :physics_(physics),world_(spawns,false){}
    void supply(int id,int health,int slot,int ammo){world_.supply(id,health,slot,ammo);}
    void harm(int id,int amount){world_.hurt(*this,id,amount);}
    void restorePlayer(int id,const arena::PlayerView& state){world_.restorePlayer(id,state);}
    void armor(int id,int amount){world_.armor(id,amount);}
    void empower(int id,bool offense){world_.empower(id,offense);}
    void hazardMissile(arena::Vec p,arena::Vec velocity){world_.hazardMissile(p,velocity);}
    void connect(int player, wi::ecs::Entity& body, DirectX::XMFLOAT3 spawnEye);
    void detach(int player);
    void forget(int player);
    void control(int player, const arena::Command&, DirectX::XMFLOAT3 aim, DirectX::XMFLOAT3 wish, bool jump);
    void beginTick() { world_.beginTick(); }
    void step() { world_.step(*this); }
    arena::Frame view(int player) const { return world_.view(player); }
    bool alive(int player) const { return world_.alive(player); }
    unsigned fired(int player)const{return world_.fired(player);}
    std::function<bool(int, arena::Weapon, arena::Vec, arena::Vec, const arena::Hit&)> onWeaponSegment;

  private:
    PhysicsRoom& physics_;
    arena::World world_;
    std::map<int, wi::ecs::Entity*> players_;
    std::map<int, wi::ecs::Entity> enemies_;
    std::map<int,arena::Species> kinds_;
    wi::ecs::Entity body(int id) const;
    arena::Hit trace(arena::Vec from, arena::Vec to) override;
    bool weaponSegment(int owner, arena::Weapon weapon, arena::Vec from, arena::Vec to, const arena::Hit& hit) override {
        return onWeaponSegment && onWeaponSegment(owner, weapon, from, to, hit);
    }
    arena::Vec feet(int id) override;
    void moveEnemy(int id, arena::Vec direction, float speed) override;
    void place(int id, arena::Vec feet, arena::Species kind) override;
    void remove(int id) override;
};
} // namespace room
