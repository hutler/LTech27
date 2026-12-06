#pragma once
#include "lan.h"
#include "stream_view.h"
#include "json.hpp"
struct StreamCheck {
    std::filesystem::path directory;
    bool walker=false, cold=false, complete=false;
    static constexpr auto brush="e67ca9c8-4cf5-4851-a2a9-52108518c423";
    room::WalkInput drive(const lan::Frame* f) const {
        room::WalkInput input{};
        if (!f) return input;
        if (walker && f->eye.z < -3.58f && cold && std::filesystem::exists(directory.parent_path()/"observer"/"cold")) {
            input.forward=1;
        } else {
            const float dx=1.5f-f->eye.x, dz=-2.f-f->eye.z;
            input.yaw=std::atan2(dx,dz);
            input.pitch=std::atan2(2.f-f->eye.y,std::hypot(dx,dz));
        }
        return input;
    }
    bool observe(const lan::Frame& f,const StreamView& view,const wi::scene::Scene& scene,const wi::scene::CameraComponent& camera) {
        if (!cold && view.world.state("Main")==2 && view.world.state("West")==0 && !view.entity(brush)) {
            room::writeAtomic(directory/"cold","ready"); cold=true;
        }
        const auto id=view.entity(brush);
        if (!cold || !id || view.world.state("West")!=2 || (walker && f.eye.z < -3.64f)) return false;
        const auto* object=scene.objects.GetComponent(id);
        const auto hit=scene.Intersects(wi::primitive::Ray(camera.Eye,camera.At,0,12));
        if (!object || !object->IsRenderable() || hit.entity!=id) return false;
        room::writeAtomic(directory/"result.json",nlohmann::json{{"player",f.player},{"tick",f.tick},{"guid",brush},
            {"west",view.world.ready()},{"eye",{f.eye.x,f.eye.y,f.eye.z}},{"hit",{hit.position.x,hit.position.y,hit.position.z}}}.dump(2));
        return true;
    }
};
