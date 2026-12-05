#pragma once
#include "episode_host.h"
#include "episode_spatial_audio.h"

namespace episode {
struct FootstepStats {
    static constexpr unsigned remoteTag = 1u << 12;
    unsigned events = 0, remote = 0, played = 0, splashes = 0;
    float minRight = 0, maxRight = 0, maxDistance = 0;
};
class FootstepEffects {
    std::array<std::array<wi::audio::Sound,3>,6> clips;
    SpatialVoices voices{12};
    wi::ecs::Entity spray{}, dust{};
    unsigned generation = 0, newest = 0;
  public:
    FootstepStats stats;
    void load(wi::scene::Scene& scene, const std::filesystem::path& audio);
    void update(wi::scene::Scene& scene, const wi::scene::CameraComponent& camera, const Frame& frame);
};
}
