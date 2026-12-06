#pragma once
#include "room_physics.h"
#include "stream_commands.h"
#include "submap_stream.h"
#include <set>
namespace room {
class RoomStream {
public:
    RoomStream(PhysicsRoom& physics,const std::filesystem::path& manifest);
    streaming::World world;
    void tick();
    void player(unsigned id,DirectX::XMFLOAT3 feet);
    void depart(unsigned player);
    struct RayHit { bool hit; std::string guid; DirectX::XMFLOAT3 point; };
    RayHit ray(DirectX::XMFLOAT3 start,DirectX::XMFLOAT3 end) const;
private:
    PhysicsRoom& physics;
    std::map<wi::ecs::Entity,std::string> bodies;
    std::map<std::string,wi::ecs::Entity> byGuid;
    struct Trigger { streaming::Object object; std::set<unsigned> inside; };
    std::map<std::string,Trigger> triggers;
    script::Function<bool,const char*,unsigned,const char*> enter{"on_trigger_enter"};
    std::unique_ptr<script::Module> script;
    streaming::Commands commands;
};
}
