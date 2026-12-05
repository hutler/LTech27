#pragma once
#include "WickedEngine.h"
#include "arena/protocol.h"
#include <filesystem>
#include <map>
#include <string>

namespace episode {
struct MonsterRig {
    wi::scene::Scene source;
    std::map<std::string, size_t> clips;
    std::map<wi::ecs::Entity, wi::ecs::Entity> materials;
    void load(wi::scene::Scene& scene, const std::filesystem::path& file);
};

struct SkinnedMonster {
    wi::ecs::Entity root = 0, mesh = 0, hips = 0;
    const MonsterRig* rig = nullptr;
    std::map<wi::ecs::Entity, wi::ecs::Entity> nodes;
    std::string clip;
    unsigned since = 0, hurtUntil = 0;
    unsigned lastHit = 0;
    arena::Vec impact{};
    float hitTime = 1, deathTime = 0;
    int health = -1;
    bool preparingRagdoll = false, ragdoll = false;
    bool dog = false;
    std::vector<wi::ecs::Entity> dogBodies, dogJoints;
    float poseHold = 0;
    void spawn(wi::scene::Scene& scene, const MonsterRig& asset, const std::string& species);
    void update(wi::scene::Scene& scene, const arena::EnemyView& actor, unsigned tick, float dt);
    void remove(wi::scene::Scene& scene);
  private:
    void releaseDog(wi::scene::Scene& scene);
};
}
