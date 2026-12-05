#pragma once
#include "episode_host.h"
#include "episode_spatial_audio.h"

namespace episode {
struct ImpactStats {
    unsigned events = 0, emitted = 0, played = 0;
};
inline unsigned impactTag(const WeaponImpact& hit, int listener) {
    const unsigned slot = unsigned(hit.weapon)*5 + unsigned(hit.surface)-1;
    return 1u << (slot + (hit.player == listener ? 0 : 10));
}
class ImpactEffects {
    std::array<wi::audio::Sound,6> clips;
    std::array<std::array<wi::ecs::Entity,6>,6> emitters{};
    wi::graphics::Texture soft;
    SpatialVoices voices{24};
    unsigned newest = 0, generation = 0;
    wi::EmittedParticleSystem& emitter(wi::scene::Scene&, Surface, arena::Vec normal);
  public:
    ImpactStats stats;
    void load(const std::filesystem::path& audio);
    void update(wi::scene::Scene&, const wi::scene::CameraComponent&, const Frame&);
    unsigned liveMaterials(const wi::scene::Scene&) const;
};
}
