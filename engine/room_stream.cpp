#include "room_stream.h"
namespace room {
RoomStream::RoomStream(PhysicsRoom& physics,const std::filesystem::path& manifest)
    : world(manifest),physics(physics),commands{
        [this](const char* name){return world.request(name,true);},
        [this](const char* name){return world.request(name,false);},
        [this](const char* name){return world.state(name);}} {
    if (!world.scriptFile().empty())
        script=std::make_unique<script::Module>(world.scriptFile(),std::initializer_list<script::Export*>{&enter},
            "submap triggers","",false,streaming::bindCommands);
    world.request(world.startup(),true);
}
void RoomStream::tick() {
    world.tick([this](const streaming::Object& o){
        if (o.kind==streaming::Object::Trigger) {
            if (!script || world.state(o.target)<0) throw std::runtime_error("Unbound submap trigger "+o.guid);
            triggers.emplace(o.guid,Trigger{o,{}});
            return;
        }
        const auto id=physics.addStaticBox(o.low,o.high);
        bodies[id]=o.guid; byGuid[o.guid]=id;
    },[this](const streaming::Object& o){
        if (o.kind==streaming::Object::Trigger) { triggers.erase(o.guid); return; }
        const auto id=byGuid.at(o.guid);
        physics.removeStaticBox(id); bodies.erase(id); byGuid.erase(o.guid);
    });
}
void RoomStream::player(unsigned id,DirectX::XMFLOAT3 feet) {
    for (auto& [guid,trigger]:triggers) {
        const auto& t=trigger.object;
        const bool inside=feet.x>=t.low[0] && feet.x<=t.high[0] && feet.y>=t.low[1] && feet.y<=t.high[1]
            && feet.z>=t.low[2] && feet.z<=t.high[2];
        if (!inside) { trigger.inside.erase(id); continue; }
        if (!trigger.inside.insert(id).second) continue;
        streaming::Scope scope(commands);
        if (!enter(guid.c_str(),id,t.target.c_str())) throw std::runtime_error("Trigger script rejected "+guid);
        std::printf("stream enter player=%u trigger=%s target=%s tick=%u\n",id,guid.c_str(),t.target.c_str(),physics.ticks());
    }
}
void RoomStream::depart(unsigned player) { for (auto& entry:triggers) entry.second.inside.erase(player); }
RoomStream::RayHit RoomStream::ray(DirectX::XMFLOAT3 start,DirectX::XMFLOAT3 end) const {
    const auto hit=physics.trace(start,end);
    const auto it=bodies.find(hit.entity);
    return {hit.entity!=wi::ecs::INVALID_ENTITY,it==bodies.end()?std::string{}:it->second,hit.point};
}
}
