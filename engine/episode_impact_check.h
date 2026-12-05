#pragma once
#include "episode_host.h"
#include <cmath>
#include <stdexcept>

namespace episode {
inline void verifyImpactGeometry() {
    Brush wall{{0,0,0},{0,1,1},{{0,0,0},{0,0,1},{0,1,1},{0,0,0},{0,1,1},{0,1,0}},
        {Surface::Metal,Surface::Stone}};
    if (wall.impactSurface({0,.48f,.52f},{1,0,0}) != Surface::Metal ||
        wall.impactSurface({0,.52f,.48f},{1,0,0}) != Surface::Stone ||
        wall.impactSurface({0,.52f,.48f},{-1,0,0}) != Surface::Default)
        throw std::runtime_error("Wall impact selected the wrong triangle or face");
    Data strip;
    strip.nodes = {{0,1,-1},{1,-1,-2}};
    strip.planes = {{{1,0,0},0},{{1,0,0},1}};
    strip.contentsByLeaf = {-1,-3};
    auto boundaries = strip.liquidBoundaries({-2,0,0},{2,0,0});
    if (boundaries.size() != 2 || boundaries[0].point.x != 0 || boundaries[1].point.x != 1 ||
        boundaries[0].normal.x != -1 || boundaries[1].normal.x != 1 ||
        !strip.liquidBoundaries({.2f,0,0},{.9f,0,0}).empty())
        throw std::runtime_error("Incorrect liquid entry/exit intersections");
}

// Both clients supply their ordinary fire commands. The diagnostic server only positions them.
struct ImpactRange {
    static constexpr unsigned phaseTicks = 195;
    unsigned age = 0;
    void update(Campaign& game) {
        if (!age && (!game.view(1).combat.self.fired || !game.view(2).combat.self.fired)) return;
        if (age % phaseTicks == 0) {
            const arena::Vec positions[] = {{-91.17f,-2.46f,13.22f},{-48,-6.94f,8.62f},{-38.3f,-6.43f,5.50f}};
            const arena::Vec librePositions[] = {{-17.33f,-.95f,17.67f},{-40.64f,-.95f,21.83f},{-65,-1.96f,12.7f}};
            const bool libre = game.data().entities.front().get("ltech_source_map") == "lq_e0m1";
            const auto feet = (libre ? librePositions : positions)[(age/phaseTicks)%3];
            game.relocate(1,feet);
            game.relocate(2,feet+arena::Vec{1.35f,0,0});
        }
        ++age;
    }
};
inline Input impactRangeInput(const Frame& frame, bool libre) {
    Input input;
    input.walk.pitch = libre ? (frame.eye.x < -58.f ? -.41f : -1.08f) :
        (frame.eye.x > -43.f && frame.eye.x < -32.f ? -.70f : -1.08f);
    input.walk.combat.weapon = (frame.tick/50)%2 ? arena::Weapon::Nailgun : arena::Weapon::Shotgun;
    input.walk.combat.fire = !frame.peers.empty();
    return input;
}
}
