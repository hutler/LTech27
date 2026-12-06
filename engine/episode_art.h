#pragma once
#include "arena/protocol.h"
#include <filesystem>
#include <map>
#include <memory>
#include <vector>

namespace wi::scene {
struct Scene;
struct CameraComponent;
} // namespace wi::scene

namespace episode {
struct Data;
struct Frame;
struct WeaponVisualStats;
struct EnemyAttackStats;
struct FootstepStats;
struct ImpactStats;

class Art {
  public:
    Art();
    ~Art();
    Art(const Art &) = delete;
    Art &operator=(const Art &) = delete;
    void load(wi::scene::Scene &scene, const std::filesystem::path &content, const Data &level, bool shadows = true,
              bool useStrata = true, bool skeletal = true);
    bool supportsDDGI() const;
    bool hasStrata() const;
    bool pickupRendered(const wi::scene::Scene& scene, size_t index) const;
    void setParallax(wi::scene::Scene& scene, bool enabled);
    void setLighting(float brightness, float range);
    const WeaponVisualStats& weaponStats() const;
    const EnemyAttackStats& enemyAttackStats() const;
    const FootstepStats& footstepStats() const;
    const ImpactStats& impactStats() const;
    unsigned liveImpactMaterials(const wi::scene::Scene&) const;
    void update(wi::scene::Scene &scene, const Frame &snapshot, const wi::scene::CameraComponent &camera,
                float dt, bool resetMotion, unsigned surfaceTick, int cameraContents);
    void peers(wi::scene::Scene &scene, const std::map<int, arena::Vec> &feet, unsigned tick);

  private:
    struct Impl;
    std::unique_ptr<Impl> state_;
};
} // namespace episode
