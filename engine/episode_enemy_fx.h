#pragma once
#include "WickedEngine.h"
#include "arena/protocol.h"
#include "episode_spatial_audio.h"
#include <array>
#include <chrono>
#include <filesystem>

namespace episode {
struct EnemyAttackStats {
    unsigned events = 0, particleMask = 0, voiceMask = 0, playedMask = 0;
};

class EnemyAttackEffects {
  public:
    void load(wi::scene::Scene& scene, const std::filesystem::path& audio);
    void update(wi::scene::Scene& scene, const wi::scene::CameraComponent& camera,
                const std::vector<arena::EffectView>& effects);
    EnemyAttackStats stats;
  private:
    static constexpr size_t count = size_t(arena::AttackCue::BossThrow) + 1;
    std::array<wi::audio::Sound, count> sounds;
    std::array<wi::ecs::Entity, count> emitters{};
    SpatialVoices voices{24};
    unsigned newest = 0;
};
}
