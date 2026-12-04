#pragma once
#include "WickedEngine.h"
#include "arena/protocol.h"
#include <map>

class ArenaView {
  public:
    void load(wi::scene::Scene& scene);
    void update(wi::scene::Scene& scene, const arena::Frame& frame, const wi::scene::CameraComponent& camera,
                unsigned tick);
    bool matches(const wi::scene::Scene& scene, const arena::Frame& frame) const;

  private:
    using Entity = wi::ecs::Entity;
    struct Model {
        Entity root{};
        std::vector<Entity> parts;
    };
    std::array<Model, 4> guns_;
    std::map<int, Model> monsters_;
    std::map<unsigned, Entity> effects_;
    std::array<wi::audio::Sound, 4> sounds_;
    std::array<wi::audio::SoundInstance, 4> voices_;
    unsigned lastFire_ = 0, flashAt_ = 0;
    bool initialized_ = false;
};
