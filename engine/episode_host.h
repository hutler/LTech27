#pragma once
#include "episode_data.h"
#include "arena_host.h"
#include <memory>

namespace episode {
struct Input {
    room::WalkInput walk;
    unsigned use = 0;
    bool swimUp = false;
};
struct ViewMotion {
    bool grounded = true, swimming = false;
    float verticalSpeed = 0, aimDistance = 52;
};
enum class FootAction : uint8_t { Step, Land, Enter, Exit };
struct Footfall {
    unsigned id, tick;
    int player;
    Surface surface;
    FootAction action;
    arena::Vec point;
    unsigned variant;
};
struct WeaponImpact {
    unsigned id, tick;
    int player;
    arena::Weapon weapon;
    Surface surface;
    arena::Vec point, normal;
};
struct PlacedPickup {
    size_t index;
    std::string key, classname, model;
    arena::Vec origin;
    void apply(Data& data) const;
};
struct Frame {
    std::string level, title, message;
    unsigned tick = 0, generation = 0, turn = 0;
    float yaw = 0, pitch = 0;
    int player = 1, keys = 0, bossHits = 0;
    bool rune = false, finished = false;
    arena::Vec eye{};
    ViewMotion motion;
    arena::Frame combat;
    std::vector<arena::Vec> offsets;
    std::vector<bool> visible;
    std::vector<PlacedPickup> pickups;
    std::map<int, arena::Vec> peers;
    std::vector<Footfall> footsteps;
    std::vector<WeaponImpact> impacts;
};
class Campaign {
  public:
    Campaign(std::filesystem::path content, std::string initial);
    ~Campaign();
    void join(int id);
    void leave(int id);
    void command(int id, Input input);
    void step();
    Frame view(int id) const;
    const Data& data() const;
    const Input& input(int player) const;
    bool overlapsPickup(arena::Vec feet, size_t index) const;
    void relocate(int id,
                  arena::Vec feet); // host-side placement, used for transition and collision verification
  private:
    struct Level;
    std::filesystem::path content_;
    std::unique_ptr<Level> level_;
    unsigned tick_ = 0, generation_ = 1;
    bool rune_ = false, finished_ = false;
};
} // namespace episode
