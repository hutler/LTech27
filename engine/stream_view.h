#pragma once
#include "room_map.h"
#include "submap_stream.h"
class StreamView {
public:
    explicit StreamView(const std::filesystem::path& manifest) : world(manifest) {}
    streaming::World world;
    void update(wi::scene::Scene& scene,const streaming::Revisions& desired) {
        world.follow(desired);
        world.tick([&](const streaming::Object& o){
            if (o.kind!=streaming::Object::Brush) return;
            auto id=scene.Entity_CreateCube(o.name);
            auto* t=scene.transforms.GetComponent(id);
            const auto& l=o.low; const auto& h=o.high;
            t->Scale(DirectX::XMFLOAT3{(h[0]-l[0])*.5f,(h[1]-l[1])*.5f,(h[2]-l[2])*.5f});
            t->Translate(DirectX::XMFLOAT3{(h[0]+l[0])*.5f,(h[1]+l[1])*.5f,(h[2]+l[2])*.5f});
            t->UpdateTransform();
            scene.materials.GetComponent(id)->SetBaseColor({.26f,.49f,.65f,1});
            entities.emplace(o.guid,id);
        },[&](const streaming::Object& o){
            auto it=entities.find(o.guid);
            if(it!=entities.end()){scene.Entity_Remove(it->second);entities.erase(it);}
        });
    }
    wi::ecs::Entity entity(const std::string& guid) const {
        auto it=entities.find(guid);
        return it==entities.end()?wi::ecs::INVALID_ENTITY:it->second;
    }
private:
    std::map<std::string,wi::ecs::Entity> entities;
};
