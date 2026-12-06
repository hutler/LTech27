#pragma once
#include "WickedEngine.h"
#include "gameplay_frame.h"
#include <filesystem>
#include <map>

class GameplayView {
    struct Model { wi::ecs::Entity root{}; std::string asset; std::vector<wi::ecs::Entity> meshes;
        std::map<std::string,wi::ecs::Entity> clips;
        std::string clip;
        float bottom=0; };
    std::map<int,Model> models_;
    std::string held_;
    Model hand_;
    int lastShot_=0;
    unsigned hitTick_=0;
    static Model load(wi::scene::Scene&,const std::filesystem::path&,const std::string&);
public:
    void update(wi::scene::Scene&,const std::filesystem::path&,const gameplay::Frame&,const wi::scene::CameraComponent&,unsigned tick);
    DirectX::XMFLOAT3 location(const wi::scene::Scene&,int) const;
    bool showsClip(const wi::scene::Scene&,int,const std::string&,bool finished=false) const;
    bool showsEquipped(const wi::scene::Scene& scene) const;
    bool showsHit(const wi::scene::Scene& scene,int id) const;
    bool shown(const wi::scene::Scene&,int) const;
};

